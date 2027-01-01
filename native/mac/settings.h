// What the files of the settings window share: settings_mac.m has the window, settings_page.m what stands on a page,
// settings_parts.m what that is made of, settings_flow.m the way from the search and back, and settings_editor.m the editor.
#import "shared.h"
#import <QuartzCore/QuartzCore.h>

static const CGFloat kSide = 212, kEdge = 8, kAside = 8, kMargin = 24, kInset = 16, kWidest = 620, kTop = 52, kRoom = 132, kWays = 94, kRowH = 32, kTile = 22, kIcon = 0.26 * kTile, kNarrow = 700 - kSide - 2 * kMargin;

static const CGFloat kLine = 28, kPad = 6, kBend = 20, kAir = 40;
// No menu is larger than this, nor than the screen. What it has no room for scrolls, and half a line at the end says so.
static const CGFloat kTallest = 356, kMenuWidest = 320, kButtonWidest = 300;

// Queues what the user did, as a key and a value, until `bloodcast_form_event` asks for it.
void tell(NSString *key, NSString *value);
// The control that `form` named, as "push:clear", on the page there is.
NSView *bloodcast_settings_control(NSString *key);

static inline NSString *field(NSArray<NSString *> *line, NSUInteger i) { return i < line.count ? line[i] : @""; }

// Where words begin. AppKit takes the side of macOS for what has no side of its own.
static inline NSTextAlignment near_side(void) { return bloodcast_from_right() ? NSTextAlignmentRight : NSTextAlignmentLeft; }

static inline NSTextField *label(NSString *text, CGFloat size, int role, NSColor *color) {
    NSTextField *t = [NSTextField labelWithString:text];
    t.alignment = near_side();
    t.font = bloodcast_font(size, role);
    t.textColor = color;
    t.translatesAutoresizingMaskIntoConstraints = NO;
    t.lineBreakMode = NSLineBreakByTruncatingTail;
    [t setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    return t;
}

// Text that breaks into as many lines as it needs.
static inline NSTextField *paragraph(NSString *text, CGFloat size, NSColor *color) {
    NSTextField *t = label(text, size, size < 13 ? TYPE_NOTE : TYPE_TEXT, color);
    t.lineBreakMode = NSLineBreakByWordWrapping;
    t.maximumNumberOfLines = 0;
    t.cell.wraps = YES;
    return t;
}

static inline BOOL plain_glass(void) {
    NSWorkspace *w = NSWorkspace.sharedWorkspace;
    return w.accessibilityDisplayShouldIncreaseContrast || w.accessibilityDisplayShouldReduceTransparency;
}
static inline BOOL still(void) { return NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion; }
// The search and Settings fade into each other instead of growing: a bar is far too low for what is in Settings, with its views open too.
static inline BOOL fades(void) { return still() || bloodcast_palette_window().frame.size.height < bloodcast_words_view().frame.size.height; }

static inline BOOL is_plain(unichar c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

static inline void announce(NSWindow *w, NSString *text) {
    NSAccessibilityPostNotificationWithUserInfo(w, NSAccessibilityAnnouncementRequestedNotification,
        @{NSAccessibilityAnnouncementKey: text, NSAccessibilityPriorityKey: @(NSAccessibilityPriorityHigh)});
}
static inline CGFloat ramp(CGFloat at, CGFloat from, CGFloat to) { CGFloat t = MAX(0, MIN(1, (at - from) / (to - from))); return t * t * (3 - 2 * t); }

typedef NS_ENUM(NSInteger, Face) { FaceCard, FacePane, FacePill, FaceRow, FaceKey };
@interface BloodcastCard : NSView
// Whether it is white all the way, because something around it makes it thin.
@property(nonatomic) BOOL solid;
@property(nonatomic) Face face;
@property(nonatomic) BOOL lit, held;
+ (instancetype)with:(Face)face;
@end
// Holds what scrolls, and lets it fade out before the header and the bottom edge.
@interface BloodcastFade : NSView
@end
// A button that shows one of several choices. AppKit draws it; the menu is Bloodcast's own.
@interface BloodcastPopup : NSPopUpButton
// Only there to open its menu, below something else that looks like a button. It goes with the menu.
@property(nonatomic) BOOL bare;
- (void)unfold;
@end

// Shows which control has the keyboard, in place of macOS's blue ring: a field gets a soft edge of its own shape, and
// anything else a quiet outline, but only once Tab went there.
@interface BloodcastHalo : NSView
@property(nonatomic) CGFloat radius;
@property(nonatomic) BOOL soft;
@end
// A shortcut that is recorded anew by a click. While it records, every key is its own and not the menus'.
@interface BloodcastKeys : NSButton
@property(nonatomic, copy) NSString *target_, *caps;
@property(nonatomic) BOOL recording;
// What Tab does while it records.
@property(nonatomic, copy) void (^tab)(void);
- (instancetype)initWithTarget:(NSString *)target;
- (void)show:(NSString *)caps recording:(BOOL)on name:(NSString *)name;
@end
// What lies between the glass and the page, so that words can be read over anything. The search has the same.
@interface BloodcastShade : NSView
@property(nonatomic) CAGradientLayer *paint;
@end
// Goes from 0 to 1 and back as if on a spring, from wherever it is, so that what grows can turn around half way.
@interface BloodcastSpring : NSObject
@property(nonatomic) CGFloat grown, speed, goal;
@property(nonatomic) CADisplayLink *beat;
@property(nonatomic) CFTimeInterval last;
@property(nonatomic, weak) NSView *view;
@property(nonatomic, copy) void (^draw)(void), (^done)(void);
+ (instancetype)on:(NSView *)v draw:(void (^)(void))draw done:(void (^)(void))done;
- (void)go:(CGFloat)goal;
- (void)stop;
@end
// The shortcut that opens Bloodcast, as large keys of glass. To record another, the keys run together into one, which
// parts into the new ones.
@interface BloodcastLargeKeys : BloodcastKeys
// Wider than any of it, in the middle, so that nothing moves with the width of the button.
@property(nonatomic) NSView *stage, *glass;
// Over the glass and under the words, where the keys are held.
@property(nonatomic) CAShapeLayer *ink;
@property(nonatomic) NSLayoutConstraint *wide;
@property(nonatomic) NSMutableArray<NSView *> *faces;
@property(nonatomic) NSArray<NSTextField *> *words, *old;
@property(nonatomic) NSArray<NSNumber *> *old_alpha;
@property(nonatomic) NSArray<NSValue *> *from, *to;
@property(nonatomic) BloodcastSpring *spring;
@property(nonatomic, copy) NSString *drawn;
@end
// The round + at the end of a heading.
@interface BloodcastPlus : NSButton
@end
// A field on glass. A click beside the words is one on the field.
@interface BloodcastWell : NSView
@property(nonatomic) NSTextField *field;
// Empties a search.
@property(nonatomic) NSButton *wipe;
+ (instancetype)with:(NSTextField *)f high:(CGFloat)high;
+ (instancetype)search:(NSTextField *)f;
- (void)empty:(id)sender;
- (void)typed;
@end
// Holds what is in the menu upside up.
@interface BloodcastSheet : NSView
@end
@interface BloodcastLine : NSView
@property(nonatomic, copy) void (^take)(void);
@end
@class BloodcastPopup;
// The open menu of a popup button. The button itself turns into it: its shape stretches into the menu's glass while the
// choice it shows goes to its place among the others, and all that goes back again. The button is hidden meanwhile, so
// that there is only ever one of the two. The keyboard stays in the window below.
@interface BloodcastMenu : NSObject
@property(nonatomic, weak) BloodcastPopup *owner;
@property(nonatomic) NSPanel *panel;
@property(nonatomic) NSView *glass, *clip, *sheet, *face;
@property(nonatomic) NSImageView *arrows, *mark;
@property(nonatomic) BloodcastCard *lit;
// How much of the list is above the menu, and what shows where that is.
@property(nonatomic) CGFloat above, tall, remainder;
@property(nonatomic) NSView *thumb;
@property(nonatomic) CADisplayLink *pull;
@property(nonatomic) NSMutableArray<BloodcastLine *> *lines;
@property(nonatomic) NSInteger sel;
@property(nonatomic) NSRect from, to;
@property(nonatomic) BloodcastSpring *spring;
@property(nonatomic) BOOL open, went;
// Where the menu was opened from and where the pointer is, on the screen.
@property(nonatomic) NSPoint pressed, at;
@property(nonatomic) id watch;
- (void)open:(BloodcastPopup *)b;
- (NSEvent *)see:(NSEvent *)e;
- (NSInteger)row_at:(NSPoint)at;
- (void)scroll_by:(CGFloat)y;
- (void)fold;
- (void)end;
@end
// A field for an alias. It opens its pill when it gets the keyboard.
@interface BloodcastAlias : NSTextField
@property(nonatomic, copy) void (^begin)(void);
@end
// A row of the Shortcuts page: what it is for, the button that records, and a pill of glass with the alias, which slides
// out from behind the button while there is a use for it. The name has all the room that the pill leaves.
@interface BloodcastBind : NSTableCellView
@property(nonatomic) BloodcastKeys *keys;
@property(nonatomic) NSView *pill;
@property(nonatomic) BloodcastAlias *alias;
@property(nonatomic) NSLayoutConstraint *wide;
@property(nonatomic) NSTextField *name, *kind;
@property(nonatomic, copy) NSString *target;
- (void)slide:(BOOL)out jump:(BOOL)jump;
@end
extern BloodcastMenu *g_menu;

NSString *cap_word(NSString *cap);
NSString *said_caps(NSString *caps);
NSView *glass_of(CGFloat radius);
void bend_glass(NSView *glass, CGFloat bend);
NSRect menu_place(NSRect at, NSSize whole, NSRect room, bool from_right);

// Lies over the window while the editor is open, dims what is below and keeps clicks from it.
@interface BloodcastVeil : NSView
@property(nonatomic, copy) void (^click)(void);
@end
typedef NS_ENUM(NSInteger, Question) { AskNothing, AskLeave, AskTheirs };
// A text file of the user's, edited in Settings. Its glass grows out of the button that opened it. Nothing that was
// typed gets lost: a file that changed meanwhile is never written over unasked, and what is not saved yet is also kept
// in a draft beside the file, which comes back when the editor opens again.
@interface BloodcastEditor : NSObject <NSTextViewDelegate>
@property(nonatomic, copy) NSString *path, *key, *help;
@property(nonatomic) NSData *base;
@property(nonatomic) BOOL marked, dirty, saved, closing, locked, lost;
@property(nonatomic) Question asks;
@property(nonatomic, copy) void (^then)(void);
@property(nonatomic) NSArray<NSString *> *problems;
// The line that the first of them is about, or 0.
@property(nonatomic) NSInteger bad_line;
@property(nonatomic) BloodcastVeil *veil;
@property(nonatomic) NSView *glass, *clip, *sheet;
@property(nonatomic) NSTextView *text;
@property(nonatomic) NSTextField *foot;
@property(nonatomic) NSButton *save, *yes, *no;
@property(nonatomic) BloodcastSpring *spring;
@property(nonatomic) NSRect from;
- (NSString *)draft;
- (void)open:(NSButton *)b path:(NSString *)path title:(NSString *)title help:(NSString *)help;
- (void)found:(NSArray<NSArray<NSString *> *> *)all;
- (void)look;
// Closes it and then does `then`. With changes it asks first.
- (void)leave:(void (^)(void))then;
- (void)end;
@end
extern BloodcastEditor *g_editor;

// A page starts at its top.
@interface BloodcastPage : NSView
@end
@interface BloodcastSettings : NSObject <NSWindowDelegate, NSToolbarDelegate, NSTableViewDataSource, NSTableViewDelegate, NSTextFieldDelegate>
@property(nonatomic) NSWindow *window;
@property(nonatomic) NSTableView *side, *table;
@property(nonatomic) NSTextField *find, *find_target;
@property(nonatomic) NSPopUpButton *shown;
// The row whose alias can be typed, and the keys that the recording one had.
@property(nonatomic, copy) NSString *opened, *keys_before;
// The files that buttons edit, with what the rows of those are called, and what is wrong in any file.
@property(nonatomic) NSMutableDictionary<NSString *, NSString *> *files, *titles;
@property(nonatomic) NSArray<NSArray<NSString *> *> *problems;
@property(nonatomic) NSScrollView *scroll, *grid;
@property(nonatomic) NSView *content, *head;
@property(nonatomic) NSToolbarItemGroup *ways;
// How wide the room before them is.
@property(nonatomic) NSLayoutConstraint *room;
@property(nonatomic) NSTextField *note, *none, *name;
@property(nonatomic) BloodcastCard *pill;
@property(nonatomic) NSUInteger notes;
@property(nonatomic) NSView *note_box;
@property(nonatomic) NSArray<NSArray<NSString *> *> *pages, *rows, *sides;
@property(nonatomic) NSMutableDictionary<NSString *, NSView *> *controls;
@property(nonatomic) NSMutableDictionary<NSString *, NSTextField *> *subs;
@property(nonatomic, copy) NSString *shape, *shown_note, *heard_turn, *recording, *where, *last;
@property(nonatomic) BOOL filling, fresh;
@property(nonatomic) BloodcastSample *stage;
// One more than the turn of the language that the window is in, so that 0 is none.
@property(nonatomic) uint32_t worded;
// Whether it was made for a language that starts from the right.
@property(nonatomic) BOOL from_right;
// While the palette turns into this window, or back: where it was, where this one belongs, and what moves in.
@property(nonatomic) BloodcastSpring *flow;
@property(nonatomic) NSRect flow_from, flow_to;
@property(nonatomic) NSView *left, *right;
@property(nonatomic) NSLayoutConstraint *left_at, *right_at;
@property(nonatomic) BOOL appears, handed;
@property(nonatomic) NSArray<NSString *> *stops;
// The button that asked the question on the page.
@property(nonatomic) NSString *asker;
@end

@interface BloodcastSettings (Page)
- (NSArray<NSString *> *)row_of:(NSString *)target;
- (BloodcastBind *)bind_of:(NSString *)target;
- (void)hint:(NSString *)target;
- (void)close_opened;
- (void)recorded:(NSString *)was;
- (void)fill_table:(NSArray<NSArray<NSString *> *> *)rows;
- (void)lay_out:(NSArray<NSArray<NSString *> *> *)lines;
- (void)fill_control:(NSArray<NSString *> *)c name:(NSString *)name help:(NSString *)help;
- (void)choose_side:(NSInteger)page;
@end
@interface BloodcastSettings (Flow)
- (void)step_out;
- (void)flow:(CGFloat)goal;
- (void)flow_to:(CGFloat)g;
@end
extern BloodcastSettings *g_settings;
// Whether the palette is turning into this window.
extern BOOL g_flowing;
// Fades what the palette shows to `to`. With 1 it is all there again at once.
void palette_words(CGFloat to, CFTimeInterval lasts);
