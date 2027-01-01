// The short videos in What's New. macOS plays them in a view between the words of the palette and its glass buttons,
// so that Bloodcast itself draws nothing for them. Each has a still picture, which is its first frame: that is small and comes
// first, and is all there is until a click for who asked for less motion. Both come from the release on GitHub, once.
#import "shared.h"
#import <AVFoundation/AVFoundation.h>
#import <QuartzCore/QuartzCore.h>
#include <dlfcn.h>

#define FILM_BEND 12
#define FILM_MOST (4 << 20)

// Only a view of the films. Clicks and the wheel go to the notes below.
@interface BloodcastScreen : NSView
@end
@implementation BloodcastScreen
- (BOOL)isFlipped { return YES; }
- (NSView *)hitTest:(NSPoint)p { (void)p; return nil; }
- (BOOL)isAccessibilityElement { return NO; }
@end

@interface BloodcastFilm : NSObject
@property(nonatomic) NSString *url, *name;
@property(nonatomic) BloodcastScreen *view;
@property(nonatomic) NSView *button;
@property(nonatomic) AVQueuePlayer *player;
@property(nonatomic) AVPlayerLooper *looper;
@property(nonatomic) AVPlayerLayer *picture;
// Whether any of it can be seen, whether it is to play then, and whether its file and its still were asked for.
@property(nonatomic) BOOL seen, wanted, asked, posed;
@property(nonatomic) CFTimeInterval failed, unposed;
@end

static NSMutableDictionary<NSString *, BloodcastFilm *> *g_films;
static BloodcastScreen *g_screen;

// The name of a film of ours, or nil. The notes come from the network, and nothing else may be fetched because of them.
static NSString *film_name(NSString *url) {
    NSString *ours = @"https://github.com/ChloeVPin/Bloodcast/releases/download/";
    if (![url hasPrefix:ours]) return nil;
    NSArray<NSString *> *p = [[url substringFromIndex:ours.length] componentsSeparatedByString:@"/"];
    if (p.count != 2 || ![p[1] hasSuffix:@".mp4"]) return nil;
    NSCharacterSet *odd = [NSCharacterSet characterSetWithCharactersInString:@"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_."].invertedSet;
    for (NSString *x in p) if (!x.length || x.length > 80 || [x hasPrefix:@"."] || [x rangeOfCharacterFromSet:odd].length) return nil;
    return p[1].stringByDeletingPathExtension;
}

// Whether `url` is a film that can be shown here. Another one stays a link, and before macOS 26 they all do: there is no glass
// that cuts them off below the search field.
uint64_t bloodcast_film_known(const uint8_t *url, size_t len) {
    if (@available(macOS 26.0, *)) @autoreleasepool { return film_name(bloodcast_text_of(url, len)) != nil; }
    return 0;
}

@implementation BloodcastFilm
- (instancetype)initWith:(NSString *)url {
    if (!(self = [super init])) return nil;
    self.url = url;
    self.name = film_name(url);
    self.wanted = !bloodcast_less_motion();
    self.view = [BloodcastScreen new];
    self.view.wantsLayer = YES;
    self.view.layer.cornerRadius = FILM_BEND;
    self.view.layer.cornerCurve = kCACornerCurveContinuous;
    self.view.layer.masksToBounds = YES;
    self.view.layer.contentsGravity = kCAGravityResizeAspectFill;
    // What stands there until the picture comes.
    self.view.layer.backgroundColor = [NSColor colorWithWhite:0.5 alpha:0.14].CGColor;
    [self sign];
    return self;
}
// The button in the middle while it stands still.
- (void)sign {
    if (self.wanted) { [self.button removeFromSuperview]; self.button = nil; return; }
    if (self.button) return;
    NSView *b = nil;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) {
        NSGlassEffectView *g = [NSGlassEffectView new];
        g.cornerRadius = 26;
        b = g;
    }
#endif
    if (!b) {
        b = [NSView new];
        b.wantsLayer = YES;
        b.layer.cornerRadius = 26;
        b.layer.backgroundColor = [NSColor colorWithWhite:0 alpha:0.55].CGColor;
    }
    b.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    NSImageView *i = [NSImageView imageViewWithImage:[NSImage imageWithSystemSymbolName:@"play.fill" accessibilityDescription:nil]];
    i.symbolConfiguration = [NSImageSymbolConfiguration configurationWithPointSize:20 weight:NSFontWeightMedium];
    i.contentTintColor = NSColor.whiteColor;
    // A triangle looks right a little right of the middle.
    i.frame = NSMakeRect(2, 0, 52, 52);
    [b addSubview:i];
    NSSize s = self.view.bounds.size;
    b.frame = NSMakeRect(round(s.width / 2) - 26, round(s.height / 2) - 26, 52, 52);
    b.autoresizingMask = NSViewMinXMargin | NSViewMaxXMargin | NSViewMinYMargin | NSViewMaxYMargin;
    [self.view addSubview:b];
    self.button = b;
}
- (void)go {
    if (self.seen && self.wanted) { if (self.player) [self.player play]; else [self ask]; } else [self.player pause];
}
// Hands over its file of `type`, from the last time or from GitHub. It begins with `start`, `skip` bytes in. Without one it
// gets nil, and later is another try.
- (void)get:(NSString *)type start:(NSData *)start skip:(NSUInteger)skip then:(void (^)(NSURL *))then {
    NSURL *kept = [NSFileManager.defaultManager URLsForDirectory:NSCachesDirectory inDomains:NSUserDomainMask].firstObject;
    // Each release has a folder of its own there, too.
    kept = [[kept URLByAppendingPathComponent:@"Bloodcast/news" isDirectory:YES] URLByAppendingPathComponent:self.url.stringByDeletingLastPathComponent.lastPathComponent isDirectory:YES];
    NSURL *file = [kept URLByAppendingPathComponent:[self.name stringByAppendingPathExtension:type]];
    if ([file checkResourceIsReachableAndReturnError:nil]) { then(file); return; }
    NSString *from = [[self.url substringToIndex:self.url.length - self.url.pathExtension.length] stringByAppendingString:type];
    bloodcast_fetch(from, @"application/octet-stream", FILM_MOST, ^(NSData *data) {
        if (data.length < skip + start.length || ![[data subdataWithRange:NSMakeRange(skip, start.length)] isEqual:start]) { then(nil); return; }
        [NSFileManager.defaultManager createDirectoryAtURL:kept withIntermediateDirectories:YES attributes:nil error:nil];
        then([data writeToURL:file atomically:YES] ? file : nil);
    });
}
- (void)pose {
    if (self.posed || (self.unposed && CACurrentMediaTime() - self.unposed < 30)) return;
    self.posed = YES;
    __weak BloodcastFilm *same = self;
    [self get:@"jpg" start:[NSData dataWithBytes:"\xFF\xD8\xFF" length:3] skip:0 then:^(NSURL *file) {
        NSImage *still = file ? [[NSImage alloc] initWithContentsOfURL:file] : nil;
        if (still) same.view.layer.contents = still;
        else same.posed = NO, same.unposed = CACurrentMediaTime();
    }];
}
- (void)ask {
    if (self.asked || (self.failed && CACurrentMediaTime() - self.failed < 30)) return;
    self.asked = YES;
    __weak BloodcastFilm *same = self;
    [self get:@"mp4" start:[NSData dataWithBytes:"ftyp" length:4] skip:4 then:^(NSURL *file) {
        if (file) [same open:file];
        else same.asked = NO, same.failed = CACurrentMediaTime();
    }];
}
- (void)open:(NSURL *)file {
    // Loaded with the first film, and not whenever Bloodcast starts.
    static BOOL there;
    if (!there) there = dlopen("/System/Library/Frameworks/AVFoundation.framework/AVFoundation", RTLD_LAZY) != NULL;
    if (!there) return;
    AVPlayerItem *item = [NSClassFromString(@"AVPlayerItem") playerItemWithURL:file];
    self.player = [NSClassFromString(@"AVQueuePlayer") queuePlayerWithItems:@[]];
    self.player.muted = YES;
    self.player.preventsDisplaySleepDuringVideoPlayback = NO;
    self.looper = [NSClassFromString(@"AVPlayerLooper") playerLooperWithPlayer:self.player templateItem:item];
    self.picture = [NSClassFromString(@"AVPlayerLayer") playerLayerWithPlayer:self.player];
    self.picture.frame = self.view.layer.bounds;
    self.picture.autoresizingMask = kCALayerWidthSizable | kCALayerHeightSizable;
    // Nothing is drawn before its first frame, and that is the same as the picture below.
    [self.view.layer insertSublayer:self.picture atIndex:0];
    [self go];
}
- (void)end {
    [self.player pause];
    [self.looper disableLooping];
    [self.picture removeFromSuperlayer];
    [self.view removeFromSuperview];
}
@end

// Lays the films over the notes. `urls` has one in each line, and `rects` x, y, width, height and opacity of each, in
// points from the window's top left. Those that are not named any more go. Returns 1 when one of them moved. That
// is not shown before `bloodcast_films_go`.
uint64_t bloodcast_films(const uint8_t *urls, size_t len, const float *rects, size_t count) {
    if (!count && !g_films.count) return 0;
    uint64_t moved = 0;
    @autoreleasepool {
        NSView *root = bloodcast_palette_window().contentView, *words = bloodcast_words_view();
        NSArray<NSString *> *names = count ? [bloodcast_text_of(urls, len) componentsSeparatedByString:@"\n"] : @[];
        if (!g_films) g_films = [NSMutableDictionary dictionary];
        for (NSString *u in g_films.allKeys) if (![names containsObject:u]) { [g_films[u] end]; [g_films removeObjectForKey:u]; }
        if (!count || !root || !words) { [g_screen removeFromSuperview]; g_screen = nil; return 0; }
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        if (g_screen.superview != root) {
            [g_screen removeFromSuperview];
            g_screen = [[BloodcastScreen alloc] initWithFrame:root.bounds];
            g_screen.wantsLayer = YES;
            g_screen.layer.masksToBounds = YES;
            [root addSubview:g_screen positioned:NSWindowAbove relativeTo:words];
        }
        // They fade out where the words do.
        if (!g_screen.layer.mask) g_screen.layer.mask = [CALayer layer];
        CGFloat head = bloodcast_same_fade(g_screen.layer.mask), high = root.bounds.size.height - head;
        // It starts below the search field, where the notes do.
        NSRect list = NSMakeRect(0, root.isFlipped ? head : 0, root.bounds.size.width, high);
        if (!NSEqualRects(g_screen.frame, list)) g_screen.frame = list;
        g_screen.layer.mask.frame = CGRectOffset(g_screen.layer.mask.frame, 0, -head);
        for (NSUInteger i = 0; i < names.count && i * 5 + 4 < count; i++) {
            const float *r = rects + i * 5;
            BloodcastFilm *f = g_films[names[i]];
            if (!f) {
                if (!film_name(names[i])) continue;
                g_films[names[i]] = f = [[BloodcastFilm alloc] initWith:names[i]];
                [g_screen addSubview:f.view];
            }
            // The notes are turned round for a language that is written from the right.
            NSRect at = NSMakeRect(bloodcast_from_right() ? list.size.width - r[0] - r[2] : r[0], r[1] - head, r[2], r[3]);
            if (!NSEqualRects(f.view.frame, at) || f.view.alphaValue != r[4]) {
                f.view.frame = at;
                f.view.alphaValue = r[4];
                moved = 1;
            }
            [f pose];
            BOOL seen = r[4] > 0 && NSIntersectsRect(at, g_screen.bounds);
            if (seen != f.seen) { f.seen = seen; [f go]; }
            // One that comes next is fetched before it does.
            else if (!seen && f.wanted) [f ask];
        }
        // Left open when one moved, or it would be on its way before the words are drawn.
        if (!moved) [CATransaction commit];
    }
    return moved;
}

// Of Blood: 0 when the last picture of a window is finished.
extern uint64_t blood_ui_gpu_fence(uint64_t window, uint64_t picture);

// Shows what `bloodcast_films` moved, with the words that were drawn since. macOS would show the words of the time before
// when their picture is not ready yet, so this waits for it, never longer than a frame. A picture that is finished takes
// up to 2 ms more until macOS has it, which was measured and is nowhere to be asked.
void bloodcast_films_go(uint64_t window) {
    CFTimeInterval late = CACurrentMediaTime() + 0.005;
    while (blood_ui_gpu_fence(window, 0) && CACurrentMediaTime() < late) usleep(200);
    usleep(2500);
    [CATransaction commit];
}

// Plays the film, or stops it.
void bloodcast_film_press(const uint8_t *url, size_t len) {
    BloodcastFilm *f = g_films[bloodcast_text_of(url, len)];
    f.wanted = !f.wanted;
    [f sign];
    [f go];
}
