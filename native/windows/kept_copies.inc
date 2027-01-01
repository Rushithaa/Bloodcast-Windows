// The pictures among the copies that outlive Bloodcast. net.c has their file and its key. Part of clipboard.c.

/// Begin to write `text`, and the pictures in `packed`, each with its length in 8 bytes before it. Returns 0 when that did not begin.
uint64_t bc_copies_keep(const uint8_t *path, size_t path_len, const uint8_t *text, size_t len, const uint8_t *packed, size_t more);
/// The text that was read, and behind it the pictures. NULL when there is none. It is there until `bc_copies_let_go`.
const uint8_t *bc_copies_opened(size_t *len, const uint8_t **packed, size_t *more);
void bc_copies_let_go(void);

#ifndef HAS_COPIES
// Until net.c is there, nothing is kept.
__attribute__((weak)) uint64_t bc_copies_keep(const uint8_t *path, size_t path_len, const uint8_t *text, size_t len, const uint8_t *packed, size_t more) {
    (void)path, (void)path_len, (void)text, (void)len, (void)packed, (void)more;
    return 0;
}
__attribute__((weak)) const uint8_t *bc_copies_opened(size_t *len, const uint8_t **packed, size_t *more) {
    (void)len, (void)packed, (void)more;
    return NULL;
}
__attribute__((weak)) void bc_copies_let_go(void) {}
#endif

// Keeps `text`, and the pictures and looks with the numbers in `ids`.
uint64_t bloodcast_copies_keep(const uint8_t *path, size_t path_len, const uint8_t *text, size_t len, const uint8_t *ids, size_t ids_len) {
    Bytes all = {};
    bool ok = true;
    for (const uint8_t *at = ids, *end = ids + ids_len; ok && at < end;) {
        size_t n = 0;
        const uint8_t *bytes = bloodcast_picture(next_id(&at, end), &n);
        uint64_t size = n;
        if (bytes) ok = add_bytes(&all, &size, sizeof size) && add_bytes(&all, bytes, n);
    }
    uint64_t begun = ok ? bc_copies_keep(path, path_len, text, len, (const uint8_t *)all.data, all.len) : 0;
    free(all.data);
    return begun;
}

// Writes the text that was read and takes the pictures over. When it does not fit it only returns the length.
uint64_t bloodcast_copies_opened(uint8_t *out, size_t cap) {
    size_t len = 0, more = 0;
    const uint8_t *at, *text = bc_copies_opened(&len, &at, &more);
    if (!text) return 0;
    bc_give(text, len, out, cap);
    if (len > cap) return len;
    uint64_t n;
    for (const uint8_t *end = at + more; (size_t)(end - at) > sizeof n; at += n) {
        memcpy(&n, at, sizeof n);
        at += sizeof n;
        if (!n || n > (uint64_t)(end - at)) break;
        uint8_t *one = malloc(n);
        if (one) memcpy(one, at, n), keep_picture(one, n);
    }
    bc_copies_let_go();
    return len;
}
