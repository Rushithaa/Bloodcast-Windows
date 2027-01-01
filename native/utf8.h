// Text in a buffer of fixed size ends before a letter that does not fit whole.
#pragma once
#include <stddef.h>
#include <string.h>

// Ends `text`, which has `len` bytes and room for a zero behind them.
static inline void utf8_end(char *text, size_t len) {
    size_t last = len;
    while (last && ((unsigned char)text[last - 1] & 0xC0) == 0x80) last--;
    unsigned char first = last ? (unsigned char)text[last - 1] : 0;
    size_t whole = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : first >= 0xC0 ? 2 : 1;
    text[last && len - last + 1 < whole ? last - 1 : len] = 0;
}

static inline void utf8_copy(char *to, size_t cap, const char *from) {
    size_t len = strnlen(from, cap - 1);
    memcpy(to, from, len);
    utf8_end(to, len);
}
