// Which app of the launcher a window belongs to, for the files that tell of other programs.
#pragma once
#include "host.h"

/// The path by which the launcher knows the app of `window`: its shortcut in the Start menu, `shell:AppsFolder/ID` for one of the Store, or
/// else its program. For the caller to free, or NULL. The first call reads the Start menu, so it is for another thread than the main one.
char *bc_app_of(HWND window);
/// Whether `window` is one that people know as such. `away` is set when it is on another virtual desktop.
bool bc_is_app_window(HWND window, bool *away);
