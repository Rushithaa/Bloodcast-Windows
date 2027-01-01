#pragma once
#include <stddef.h>

// Bytes that grow. All zeros is an empty one, `data` always ends with a zero that `len` does not count, and
// the owner frees `data`.
typedef struct {
    char *data;
    size_t len, cap;
} Text;
void bloodcast_add(Text *t, const char *more);
void bloodcast_add_bytes(Text *t, const void *more, size_t len);
