// What the native files share.
#import <AppKit/AppKit.h>
@class CAGradientLayer;
#include <stddef.h>
#include <stdint.h>
#include "../type.inc"

// Cmd as a keyboard holds it, with the side that is pressed. An app that shows another computer passes on only the V without it.
#define HELD_COMMAND (kCGEventFlagMaskCommand | NX_DEVICELCMDKEYMASK)

// Bytes from Blood as text, and text as bytes for Blood: the byte count, or 0 when it does not fit.
NSString *bloodcast_text_of(const uint8_t *bytes, size_t len);
uint64_t bloodcast_put_text(NSString *text, uint8_t *out, size_t cap);
// `english` in the user's language, see native/words.inc. scripts/texts.py finds the texts by this name.
const char *bloodcast_translated(const char *english, size_t *len);
bool bloodcast_from_right(void);
const char *bloodcast_language(uint32_t *turn);
static inline NSString *W(NSString *english) {
    size_t len;
    const char *said = bloodcast_translated(english.UTF8String, &len);
    return [[NSString alloc] initWithBytes:said length:len encoding:NSUTF8StringEncoding] ?: english;
}
// The same English in another sense than W's: `about` tells which. See `Tongue.meant` in tongue.blood.
static inline NSString *WM(NSString *english, NSString *about) {
    NSString *whole = [NSString stringWithFormat:@"%@ (%@)", english, about], *said = W(whole);
    return [said isEqualToString:whole] ? W(english) : said;
}
// Ends the loop's wait for something that reaches the app without an event Blood knows.
void bloodcast_wake_loop(void);
// One of the interface icons, or nil.
NSImage *bloodcast_icon_named(NSString *name);
// The icon of the app or file at `path`, `pt` points wide, made in the background and handed over on the main thread.
void bloodcast_file_icon(NSString *path, CGFloat pt, CGFloat scale, void (^done)(NSImage *));
NSData *bloodcast_sharp_icon(NSImage *icon, size_t side);
// The name that macOS shows for an app, see kept.m, and the file that this process was started from.
NSString *bloodcast_shown_name(NSString *path);
const char *bloodcast_self_path(void);
// Whether macOS runs the app at `bundle` from a place that will be another one the next time, see one.m.
bool bloodcast_made_up_place(NSURL *bundle);
NSWindow *bloodcast_palette_window(void);
NSWindow *bloodcast_settings_window(void);
NSScreen *bloodcast_pointed_screen(void);
// The view that has the words of the palette, and its fade at the edges of the list, given to `mask` as well.
// Returns how far from the top the list starts.
NSView *bloodcast_words_view(void);
CGFloat bloodcast_same_fade(CALayer *mask);
uint64_t bloodcast_less_motion(void);
uint64_t bloodcast_more_contrast(void);
// The look that the user chose, see look.m: how solid glass is, from 0 to 1 and 0.5 unless they changed it, or 2 with more
// contrast, and how often the look of icons changed since the start. The notification comes after either did.
float bloodcast_solid(void);
NSColor *bloodcast_on_accent(void);
unsigned bloodcast_icon_turn(void);
extern NSNotificationName const BloodcastLookChanged;
// What every window of glass has, see liquid.m. Lays the shade between the glass and the words in `l`, has the glass of `w`
// bend like water, and pushes that, from -1 to 1, so that it swings.
void bloodcast_shade(CAGradientLayer *l, CGRect in, bool light);
// The same for the search, when it isn't as it should be.
void bloodcast_sync_shade(void);
// The glass of the search in its light or its dark look.
void bloodcast_glass_light(bool light);
// The view that Blood draws in, of the window with this content.
NSView *bloodcast_metal_in(NSView *root);
// The glass that a window lies on.
NSView *bloodcast_panel_in(NSView *v);
// The outline of a bar, of the list that hangs from it and of the bubbles beside it, counted from the bottom, see glass.m.
CGPathRef bloodcast_rim(NSRect bar, float radius, const float *drop, const float *wide, int bubbles, CGFloat all_w) CF_RETURNS_RETAINED;
// What Settings has beside its switches, see stage.m: choices side by side, given as pairs of a value and its words, or any of
// several signs, and the pictures of a search that show what the settings do.
@interface BloodcastPick : NSSegmentedControl
+ (instancetype)with:(NSArray<NSString *> *)pairs target:(id)target action:(SEL)action;
+ (instancetype)ticks:(NSArray<NSString *> *)all target:(id)target action:(SEL)action;
- (void)tick:(NSArray<NSString *> *)all;
// The key of the one that a click has just changed, or nothing when it was the last one that is on.
@property(nonatomic, readonly) NSString *clicked;
@property(nonatomic) NSString *value;
@end
@interface BloodcastSample : NSView
- (void)show:(NSArray<NSString *> *)line;
@end
// Bloodcast's icon on the About page, in one of the styles that macOS has for icons.
@interface BloodcastMark : NSButton
// 0 is the app's icon as macOS shows it.
@property(nonatomic) NSInteger style;
@property(nonatomic, readonly) NSInteger present;
- (void)show;
@end
static inline BOOL is_dark(NSAppearance *a) { return [[a bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]] isEqualToString:NSAppearanceNameDarkAqua]; }
void bloodcast_liquid(NSWindow *w);
// The glass a whole window lies on, with the shade above it, see settings_mac.m.
NSView *bloodcast_window_glass(void);
// Opens the page of a permission in System Settings and leads through it, see allow.m: 1 pasting, 2 the whole disk, 3 opening at
// login, 4 the clipboard.
void bloodcast_allow(uint64_t what);
void bloodcast_liquid_push(NSWindow *w, float by);
// Lays the films of What's New over its words, or without any takes them away.
uint64_t bloodcast_films(const uint8_t *urls, size_t len, const float *rects, size_t count);
void bloodcast_films_go(uint64_t window);
// A sign on a tile in the shape of an app's icon, see look.m. It is clear, and the chosen one has the color of the user.
@interface BloodcastTile : NSView
@property(nonatomic) BOOL chosen;
+ (instancetype)with:(NSString *)symbol side:(CGFloat)side corner:(CGFloat)corner;
@end
// Lays switches over the words, or without any takes them away, and the view that they are in, see switches.m.
uint64_t bloodcast_switches(const uint8_t *lines, size_t len, const float *rects, size_t count);
void bloodcast_switches_look(bool light);
NSView *bloodcast_switches_view(void);
// Asks `url` for at most `most` bytes, and hands over nil without an answer. On the main thread.
void bloodcast_fetch(NSString *url, NSString *accept, NSUInteger most, void (^done)(NSData *));
void bloodcast_fetch_for(NSURLRequest *ask, NSUInteger most, void (^done)(NSData *, NSInteger));
// Whether the palette is about to come back out of Settings.
bool bloodcast_flow_done(void);
// The process the palette was opened over, or 0.
int64_t bloodcast_target(void);
NSRunningApplication *bloodcast_app_behind(void);
void bloodcast_follow_front(void);
void bloodcast_tell(const uint8_t *text, size_t len);
// The clipboard's change count, negative for a secret. It is the same again once what an app copied for Bloodcast is gone.
int64_t bloodcast_clipboard_stamp(void);
// Whether an app may be copying for Bloodcast, and the stamp from before when what is on the clipboard came from that, or 0.
bool bloodcast_clipboard_lent(void);
int64_t bloodcast_lent_stamp(void);
// Marks what was put back on the clipboard: with the change count it got, and the stamp it had.
extern NSPasteboardType const BloodcastPutBack;
// Whether something that was started still goes on, went wrong untold, or is being told.
bool bloodcast_under_way(void);
// Takes the menu away from the icon in the menu bar.
void bloodcast_drop_icon_menu(void);
// Copied pictures, for the hand-over to a fresh Bloodcast.
NSData *bloodcast_pictures_packed(void);
void bloodcast_pictures_unpack(const uint8_t *bytes, size_t len);
// What macOS lets Bloodcast do with windows, see windows.blood.
uint64_t bloodcast_window_powers(void);
// How many screenshots are still to be read.
uint64_t bloodcast_texts_unread(void);
// Works around a fault of Metal on Intel Macs. To be called before the first window.
void bloodcast_whole_letters(void);
// The emoji `text` in the middle of a square, see native/mac/emoji.m.
uint64_t bloodcast_emoji_draw(NSString *text, float box, float pt, float scale, uint8_t *out, size_t cap);
// The letters for one of the things in ../type.inc, see type.m.
NSFont *bloodcast_font(CGFloat pt, int role);
// The path of the running program.
const char *bloodcast_self_path(void);
// Runs `program`, which reads from `in`. What it prints is kept for `bloodcast_run_read`. Returns its run number, or 0.
uint64_t bloodcast_spawn_kept(const char *program, char *const argv[], int in);
uint64_t bloodcast_run_stop(uint64_t run, uint64_t force);
uint64_t bloodcast_spawn_told(const char *program, char *const argv[], NSData *all, const char *where);
// Whether the user is choosing a colour from the screen, see system.m.
bool bloodcast_picks_color(void);
// Whether another app is in front while the palette has the keyboard, see menusearch.m.
uint64_t bloodcast_menus_lent(void);
// Sees to it that the palette, which was just shown, gets the keyboard.
void bloodcast_hold_keys(void);
// The last press of the left button in the palette, or nil after one that opens a menu.
NSEvent *bloodcast_last_press(void);
// A copied picture as PNG, or nil when it is gone, keeping one, and the number that it is known by.
NSData *bloodcast_picture(uint64_t name);
void bloodcast_keep_picture(uint64_t name, NSData *png);
uint64_t bloodcast_picture_name(NSData *png);
// Whether something is dragged out of the search, or still being written where it was dropped, see drag.m.
bool bloodcast_drag_busy(void);
void bloodcast_fetch_picture(NSString *url, void (^done)(NSData *));
