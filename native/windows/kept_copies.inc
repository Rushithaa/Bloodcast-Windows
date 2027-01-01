// Copies on the disk, for those who want them to outlive Bloodcast, as native/kept_copies.h has them, which needs POSIX: the same file, sealed
// in the same way. The key is where Windows keeps passwords, in the Credential Manager. Part of clipboard.c.
#include "../sealed.h"
#include <wincred.h>

#define COPIES_SIGN "Bloodcast copies 1\n"
#ifndef COPIES_ITEM
#define COPIES_ITEM L"Bloodcast/Kept copies"
#endif
enum { COPIES_HEAD = sizeof COPIES_SIGN - 1, COPIES_MOST = 192 << 20 };
enum { COPIES_IDLE, COPIES_DONE, COPIES_NO_KEY, COPIES_FAILED, COPIES_BUSY, COPIES_DAMAGED };

// One at a time: whoever starts it leaves it alone until `copies_state` is no longer COPIES_BUSY.
static struct { wchar_t *path; uint8_t *bytes; size_t size, len; bool write; } copies;
static _Atomic int copies_state;

// Takes the key from the system. Returns 1, 0 when there is none, or -1 when it is not given out.
static int find_key(uint8_t key[SEAL_KEY]) {
    CREDENTIALW *item;
    if (!CredReadW(COPIES_ITEM, CRED_TYPE_GENERIC, 0, &item)) return GetLastError() == ERROR_NOT_FOUND ? 0 : -1;
    bool whole = item->CredentialBlobSize == SEAL_KEY;
    if (whole) memcpy(key, item->CredentialBlob, SEAL_KEY);
    SecureZeroMemory(item->CredentialBlob, item->CredentialBlobSize);
    CredFree(item);
    return whole ? 1 : -1;
}

// The same, and has it keep a new one with `make`.
static int copies_key(uint8_t key[SEAL_KEY], bool make) {
    int how = find_key(key);
    if (how || !make) return how;
    uint8_t new[SEAL_KEY];
    if (BCryptGenRandom(NULL, new, sizeof new, BCRYPT_USE_SYSTEM_PREFERRED_RNG)) return -1;
    CREDENTIALW item = { .Type = CRED_TYPE_GENERIC, .TargetName = COPIES_ITEM, .CredentialBlobSize = sizeof new, .CredentialBlob = new, .Persist = CRED_PERSIST_LOCAL_MACHINE, .UserName = L"Bloodcast" };
    // What it gives back counts: nothing may be sealed with a key that was not kept.
    bool kept = CredWriteW(&item, 0) && find_key(key) == 1 && !memcmp(key, new, sizeof new);
    SecureZeroMemory(new, sizeof new);
    return kept ? 1 : -1;
}

static void copies_let_go(void) {
    free(copies.bytes);
    copies.bytes = NULL;
    copies.size = copies.len = 0;
}

static int copies_write(void) {
    uint8_t key[SEAL_KEY], nonce[SEAL_NONCE];
    if (copies_key(key, true) != 1) return COPIES_NO_KEY;
    size_t size = COPIES_HEAD + copies.size + SEAL_MORE;
    uint8_t *sealed = malloc(size);
    bool ok = sealed && !BCryptGenRandom(NULL, nonce, sizeof nonce, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    if (ok) {
        memcpy(sealed, COPIES_SIGN, COPIES_HEAD);
        seal(key, nonce, copies.bytes, copies.size, sealed + COPIES_HEAD);
        ok = write_mine(copies.path, sealed, size);
    }
    SecureZeroMemory(key, sizeof key);
    free(sealed);
    return ok ? COPIES_DONE : COPIES_FAILED;
}

// Leaves `copies.bytes` empty when there is no such file.
static int copies_read(void) {
    DWORD is = GetFileAttributesW(copies.path);
    if (is == INVALID_FILE_ATTRIBUTES) return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND ? COPIES_DONE : COPIES_FAILED;
    if (is & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY) || !(copies.bytes = bytes_of_file(copies.path, COPIES_MOST, &copies.size))) return COPIES_FAILED;
    uint8_t key[SEAL_KEY];
    int known = copies_key(key, false);
    if (known < 0) return COPIES_NO_KEY;
    uint8_t *open = known && copies.size > COPIES_HEAD && !memcmp(copies.bytes, COPIES_SIGN, COPIES_HEAD) ? unseal(key, copies.bytes + COPIES_HEAD, copies.size - COPIES_HEAD, &copies.len) : NULL;
    SecureZeroMemory(key, sizeof key);
    // Without its key, or damaged, the file is of no use to anybody any more.
    if (!open) return COPIES_DAMAGED;
    memmove(copies.bytes, open, copies.len);
    return COPIES_DONE;
}

static DWORD WINAPI copies_work(void *unused) {
    (void)unused;
    int how = copies.write ? copies_write() : copies_read();
    if (copies.write || how != COPIES_DONE) copies_let_go();
    copies_state = how;
    wake();
    return 0;
}

static uint64_t copies_start(const uint8_t *path, size_t len, bool write) {
    free(copies.path);
    copies.path = len ? bc_wide_path(path, len) : NULL;
    copies.write = write;
    if (copies.path) {
        copies_state = COPIES_BUSY;
        if (begin_thread(copies_work, NULL)) return 1;
        copies_state = COPIES_FAILED;
    }
    copies_let_go();
    return 0;
}

// Keeps `text`, and the pictures and looks with the numbers in `ids`.
uint64_t bloodcast_copies_keep(const uint8_t *path, size_t path_len, const uint8_t *text, size_t len, const uint8_t *ids, size_t ids_len) {
    if (copies_state == COPIES_BUSY) return 0;
    copies_let_go();
    Bytes all = {};
    uint64_t size = len;
    bool ok = add_bytes(&all, &size, sizeof size) && add_bytes(&all, text, len);
    for (const uint8_t *at = ids, *end = ids + ids_len; ok && at < end;) {
        size_t n = 0;
        const uint8_t *bytes = bloodcast_picture(next_id(&at, end), &n);
        size = n;
        if (bytes) ok = all.len + n < COPIES_MOST && add_bytes(&all, &size, sizeof size) && add_bytes(&all, bytes, n);
    }
    if (!ok || all.len > COPIES_MOST - COPIES_HEAD - SEAL_MORE) {
        free(all.data);
        return 0;
    }
    copies.bytes = (uint8_t *)all.data;
    copies.size = all.len;
    return copies_start(path, path_len, true);
}

// Begins to read them again. `bloodcast_copies_opened` has them once `bloodcast_copies_state` says that it is done.
uint64_t bloodcast_copies_open(const uint8_t *path, size_t len) {
    if (copies_state == COPIES_BUSY) return 0;
    copies_let_go();
    return copies_start(path, len, false);
}

// 4 while it is being written or read. Else, once, how that went: 1 done, 2 the key was not given out, 3 it did not work,
// 5 what was read is damaged. 0 is nothing new.
uint64_t bloodcast_copies_state(void) {
    int how = copies_state;
    if (how != COPIES_BUSY) copies_state = COPIES_IDLE;
    return (uint64_t)how;
}

// Writes the text that was read and takes the pictures over. When it does not fit it only returns the length.
uint64_t bloodcast_copies_opened(uint8_t *out, size_t cap) {
    uint64_t size, n;
    if (copies_state == COPIES_BUSY || !copies.bytes || copies.len < sizeof size) return 0;
    memcpy(&size, copies.bytes, sizeof size);
    if (size > copies.len - sizeof size) return 0;
    const uint8_t *at = copies.bytes + sizeof size, *end = copies.bytes + copies.len;
    bc_give(at, size, out, cap);
    if (size > cap) return size;
    for (at += size; (size_t)(end - at) > sizeof n; at += n) {
        memcpy(&n, at, sizeof n);
        at += sizeof n;
        if (!n || n > (uint64_t)(end - at)) break;
        uint8_t *one = malloc(n);
        if (one) memcpy(one, at, n), keep_picture(one, n);
    }
    copies_let_go();
    return size;
}

// Before Bloodcast quits: waits until it is written, but not for ever.
void bloodcast_copies_wait(void) { for (int i = 0; i < 300 && copies_state == COPIES_BUSY; i++) Sleep(10); }

// Deletes them and their key. Returns 0 when the file cannot be deleted, and 2 while it is still being written or read.
uint64_t bloodcast_copies_drop(const uint8_t *path, size_t len) {
    if (copies_state == COPIES_BUSY) return 2;
    wchar_t *name = len ? bc_wide_path(path, len) : NULL;
    if (!name) return 0;
    copies_state = COPIES_IDLE;
    copies_let_go();
    bool gone = delete_mine(name);
    free(name);
    if (gone) CredDeleteW(COPIES_ITEM, CRED_TYPE_GENERIC, 0);
    return gone;
}
