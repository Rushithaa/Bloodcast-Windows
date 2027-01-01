// What app.c has for say.c.
#pragma once
#include "host.h"

/// The bytes with a zero after them. Free it.
char *bc_text(const uint8_t *bytes, size_t len);
/// The display with the pointer, and its dots per inch.
UINT bc_pointed_dpi(HMONITOR *on);
/// Whether the language of the app is written from right to left.
bool bc_words_right(void);
