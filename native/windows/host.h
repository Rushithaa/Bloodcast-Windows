// What the files of native/windows share. Strings that cross to Blood are UTF-8 with `/` between folders.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/// Memory of its own, for the caller to free. NULL when `text` is no UTF-8.
wchar_t *bc_wide(const void *text, size_t len);
/// The same, with `\` between folders: a path for the system.
wchar_t *bc_wide_path(const void *text, size_t len);
/// Memory of its own, for the caller to free, and its length when `len` is not NULL.
char *bc_utf8(const wchar_t *text, size_t *len);
/// The same with `/` between folders: a path for Blood.
char *bc_utf8_path(const wchar_t *text, size_t *len);
/// Write `text` to `out` if it fits in `cap`, and return how long it is either way.
uint64_t bc_give(const void *text, size_t len, uint8_t *out, size_t cap);
/// What was copied or looked like under `id`, see `clipboard_picture`, or NULL. Only for the main thread, until `pictures_keep`.
const uint8_t *bloodcast_picture(uint64_t id, size_t *len);
/// Have the text in the screenshots at `paths` read, one after the other. NULL ends them. They and the list are freed.
void bloodcast_read_texts(char **paths);
/// The text in the screenshot at `path`, to free, or NULL when it was not read since it was `changed`, in seconds since 1970.
char *bloodcast_text_in(const char *path, int64_t changed);
/// A run that is no process, such as the reading of a picture: the number of a new one that keeps what it prints, or 0, and its end, from
/// any thread, with all that it printed and a code, 0 when it went well.
uint64_t bc_run_begin(void);
void bc_run_end(uint64_t run, const void *printed, size_t len, uint32_t code);
/// The palette's window, or NULL before there is one.
HWND bc_palette(void);
/// `bloodcast_focus_input` gave this thread another keyboard layout, which `bloodcast_restore_input` takes back.
void bc_layout_switched(HKL before, HKL chosen);
/// For clipboard.c and hotkeys.c to have, see app.c: what the clipboard history keeps beside its text (its length when it
/// does not fit in `cap`, UINT64_MAX when it can't go along now), whether a new start would lose something under way, and
/// a shortcut that was pressed while Bloodcast rests.
uint64_t bc_clipboard_pack(uint8_t *out, size_t cap);
void bc_clipboard_unpack(const uint8_t *bytes, size_t len);
bool bc_under_way(void);
bool bc_hotkey_pressed(uint64_t id);
