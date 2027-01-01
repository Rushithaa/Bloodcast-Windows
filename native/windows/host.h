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
/// The palette's window, or NULL before there is one.
HWND bc_palette(void);
