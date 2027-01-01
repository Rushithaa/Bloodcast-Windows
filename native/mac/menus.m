// The menus that macOS draws. Blood builds a menu bar (app, Edit, View, Window) with its first window and keeps pointers into the
// Edit and Window menus, so rows are added to that bar and it is never replaced.
#import "shared.h"

#define ROW_REMOVED 8

@interface BloodcastMenus : NSObject
@end

static BloodcastMenus *g_menus;
static NSMenu *g_icon_menu;
static NSStatusItem *g_icon;
static NSString *g_icon_rows;
static uint64_t g_choice;

// Keeps the choice for the loop: a row pressed by VoiceOver, or the icon dragged away.
static void choose(uint64_t row) {
    g_choice = row;
    bloodcast_wake_loop();
}

@implementation BloodcastMenus
- (void)choose:(NSMenuItem *)row { choose((uint64_t)row.tag); }
- (void)observeValueForKeyPath:(NSString *)path ofObject:(id)object change:(NSDictionary *)change context:(void *)context {
    (void)path; (void)change; (void)context;
    // Our own switch changes it too, but then the setting is off already.
    if (object == g_icon && !g_icon.visible) choose(ROW_REMOVED);
}
@end

// Adds rows to `menu`, from `at` on: lines of number, key, modifiers and words, or empty for a separator.
static void add_rows(NSMenu *menu, NSInteger at, NSString *rows) {
    NSArray<NSString *> *lines = [rows componentsSeparatedByString:@"\n"];
    for (NSUInteger i = 0; i + 1 < lines.count; i++) {
        NSArray<NSString *> *p = [lines[i] componentsSeparatedByString:@"\t"];
        NSMenuItem *row = NSMenuItem.separatorItem;
        if (p.count == 4) {
            unichar key = (unichar)p[1].integerValue;
            NSInteger mods = p[2].integerValue;
            row = [[NSMenuItem alloc] initWithTitle:p[3] action:@selector(choose:) keyEquivalent:key ? [NSString stringWithCharacters:&key length:1] : @""];
            row.keyEquivalentModifierMask = (mods & 1 ? NSEventModifierFlagCommand : 0) | (mods & 2 ? NSEventModifierFlagShift : 0)
                                          | (mods & 4 ? NSEventModifierFlagOption : 0) | (mods & 8 ? NSEventModifierFlagControl : 0);
            row.target = g_menus;
            row.tag = p[0].integerValue;
        }
        [menu insertItem:row atIndex:at++];
    }
}

#include "menu_bar.inc"

// Puts `rows` at the top of `menu`, in place of the `had` ones there. Returns how many they are.
static NSInteger put_rows(NSMenu *menu, NSInteger had, NSString *rows) {
    while (had-- > 0) [menu removeItemAtIndex:0];
    NSInteger others = menu.numberOfItems;
    add_rows(menu, 0, rows);
    return menu.numberOfItems - others;
}

// Puts Bloodcast's rows into the app menu, a Help menu and the menu behind the icon, and says the rest of the menu bar in
// their language. There may be no menu bar yet. Returns whether there is.
uint64_t bloodcast_set_menus(const uint8_t *app, size_t app_len, const uint8_t *help, size_t help_len, const uint8_t *icon, size_t icon_len) {
    static bool in_bar;
    static NSInteger app_rows, help_rows;
    static uint32_t said_in; // One more than the turn of the language, so that 0 is none.
    NSMenu *bar = NSApp.mainMenu;
    if (!g_menus) {
        g_menus = [BloodcastMenus new];
        g_icon_menu = [[NSMenu alloc] initWithTitle:@"Bloodcast"];
    }
    if (!in_bar && bar.numberOfItems) {
        in_bar = true;
        // The View menu holds only Enter Full Screen, which no window here can do.
        for (NSMenuItem *top in bar.itemArray) {
            if ([top.submenu indexOfItemWithTarget:nil andAction:@selector(toggleFullScreen:)] >= 0) { [bar removeItem:top]; break; }
        }
        NSMenuItem *top = [bar addItemWithTitle:WM(@"Help", @"menu") action:nil keyEquivalent:@""];
        top.submenu = [[NSMenu alloc] initWithTitle:top.title];
        NSApp.helpMenu = top.submenu;
    }
    uint32_t turn;
    bloodcast_language(&turn);
    if (in_bar && said_in != turn + 1) {
        said_in = turn + 1;
        app_rows = put_rows(bar.itemArray[0].submenu, app_rows, bloodcast_text_of(app, app_len));
        help_rows = put_rows(NSApp.helpMenu, help_rows, bloodcast_text_of(help, help_len));
        say_bar(bar, NSApp.helpMenu);
    }
    NSString *rows = bloodcast_text_of(icon, icon_len);
    if (![rows isEqualToString:g_icon_rows]) {
        g_icon_rows = rows;
        [g_icon_menu removeAllItems];
        add_rows(g_icon_menu, 0, rows);
    }
    return in_bar;
}

// Shows (1) or hides (0) the icon in the menu bar, or dims it (2). Returns whether it is there, as far as macOS tells: it says
// nothing when the user has not allowed it in System Settings, Menu Bar.
uint64_t bloodcast_menu_icon(uint64_t show) {
    if (show && !g_icon && g_menus) {
        g_icon = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
        g_icon.autosaveName = @"Bloodcast";
        // Bloodcast works without it, so Cmd-dragging it away is fine.
        g_icon.behavior = NSStatusItemBehaviorRemovalAllowed;
        NSImage *mark = bloodcast_icon_named(@"bloodcast");
        mark.template = YES;
        mark.accessibilityDescription = @"Bloodcast";
        g_icon.button.image = mark;
        g_icon.menu = g_icon_menu;
        g_icon.visible = YES;
        [g_icon addObserver:g_menus forKeyPath:@"visible" options:0 context:NULL];
    }
    if (g_icon && g_icon.visible != (show != 0)) g_icon.visible = show != 0;
    g_icon.button.appearsDisabled = show == 2;
    return g_icon.visible;
}

void bloodcast_drop_icon_menu(void) { g_icon.menu = nil; }

// The number of the row chosen last, once, or 0.
uint64_t bloodcast_menu_choice(void) {
    uint64_t row = g_choice;
    g_choice = 0;
    return row;
}

static NSInteger row_in(NSMenu *menu, uint64_t row) { return menu ? [menu indexOfItemWithTag:(NSInteger)row] : -1; }

// Chooses a row as a click would, for the self-check.
uint64_t bloodcast_menu_press(uint64_t row) {
    NSMenu *menu = row_in(g_icon_menu, row) >= 0 ? g_icon_menu : NSApp.mainMenu.itemArray.firstObject.submenu;
    NSInteger at = row_in(menu, row);
    if (at < 0) return 0;
    [menu performActionForItemAtIndex:at];
    return 1;
}

// For the self-check: 1 the icon is on, 2 the app menu has its rows, 4 Bloodcast has a Dock icon, 8 the
// menu bar on screen is Bloodcast's.
uint64_t bloodcast_menu_state(void) {
    return (g_icon.visible ? 1 : 0) | (row_in(NSApp.mainMenu.itemArray.firstObject.submenu, 4) >= 0 ? 2 : 0)
         | (NSApp.activationPolicy == NSApplicationActivationPolicyRegular ? 4 : 0)
         | (NSWorkspace.sharedWorkspace.menuBarOwningApplication.processIdentifier == getpid() ? 8 : 0);
}
