// The kept copies on the disk are in net.c, and the pictures in them belong to the clipboard. What `bloodcast_copies_keep` and
// `bloodcast_copies_opened` need, see native/linux/kept_copies.c for how they use it.
#pragma once
#include <stddef.h>
#include <stdint.h>

/// Begin to write `text`, and the pictures in `packed`, each with its length in 8 bytes before it. Returns 0 when that did not begin.
uint64_t bc_copies_keep(const uint8_t *path, size_t path_len, const uint8_t *text, size_t len, const uint8_t *packed, size_t more);
/// The text that was read, and behind it the pictures. NULL when there is none. It is there until `bc_copies_let_go`.
const uint8_t *bc_copies_opened(size_t *len, const uint8_t **packed, size_t *more);
void bc_copies_let_go(void);
