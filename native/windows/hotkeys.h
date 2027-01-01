// What hotkeys.c knows that the other files of native/windows can use.
#pragma once
#include "host.h"

/// The window that the palette was opened over, or NULL. It may be closed by now: this looks.
HWND bc_target_window(void);
/// Put it in front again. False when it is gone, or when Windows does not let us.
bool bc_to_target(void);
/// Whether Bloodcast runs with enough rights to press keys in `window`.
bool bc_can_reach(HWND window);
/// Whether `window` is one that people would call an app's: not the taskbar, a tooltip or a part of another window.
bool bc_is_app_window(HWND window);
/// The process behind `window`. The frame of an app from the Store belongs to another one.
DWORD bc_process_of(HWND window);
/// How many pastes are under way. `bloodcast_busy` must not be 0 while there are any.
unsigned bc_pasting(void);
/// What `bloodcast_restore_input` is to do. It also happens by itself once another window has the keyboard.
void bc_restore_input(void);
/// Have `bloodcast_pressed_key` tell of the shortcut `id` as if it was pressed. False when another one waits there.
bool bc_hotkey_pressed(uint64_t id);
/// Have the loop that waits for messages look again. From any thread.
void bc_wake(void);
