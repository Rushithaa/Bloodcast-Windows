// How long a short message stays on the screen.
#pragma once
#include <stddef.h>
#include <stdint.h>

// Milliseconds to read `len` bytes: `least` for a few words, more for a sentence.
static inline int32_t told_ms(size_t len, int32_t least) {
    size_t ms = len < 100 ? len * 60 : 6000;
    return ms > (size_t)least ? (int32_t)ms : least;
}
