// The words in the menu bar that are not Bloodcast's own rows: the framework makes them, in English.

// What a row says, by what it does.
static NSString *bar_word(SEL does) {
    if (does == @selector(hide:)) return W(@"Hide Bloodcast");
    if (does == @selector(hideOtherApplications:)) return W(@"Hide Others");
    if (does == @selector(unhideAllApplications:)) return W(@"Show All");
    if (does == NSSelectorFromString(@"cmdQuit:")) return W(@"Quit Bloodcast");
    if (does == NSSelectorFromString(@"undo:")) return W(@"Undo");
    if (does == NSSelectorFromString(@"redo:")) return W(@"Redo");
    if (does == @selector(cut:)) return W(@"Cut");
    if (does == @selector(copy:)) return W(@"Copy");
    if (does == @selector(paste:)) return W(@"Paste");
    if (does == @selector(selectAll:)) return W(@"Select All");
    if (does == @selector(performMiniaturize:)) return W(@"Minimize");
    if (does == @selector(performZoom:)) return W(@"Zoom");
    if (does == @selector(performClose:)) return W(@"Close");
    return nil;
}

// Says all of `bar` in the language of now. macOS adds rows of its own, which are in its language already.
static void say_bar(NSMenu *bar, NSMenu *help) {
    for (NSMenuItem *top in bar.itemArray) {
        NSMenu *menu = top.submenu;
        for (NSMenuItem *row in menu.itemArray) {
            NSString *said = row.action ? bar_word(row.action) : nil;
            if (said) row.title = said;
        }
        NSString *name = menu == help ? WM(@"Help", @"menu")
            : [menu indexOfItemWithTarget:nil andAction:@selector(selectAll:)] >= 0 ? WM(@"Edit", @"menu")
            : [menu indexOfItemWithTarget:nil andAction:@selector(performMiniaturize:)] >= 0 ? WM(@"Window", @"menu") : nil;
        if (name) top.title = menu.title = name;
    }
}
