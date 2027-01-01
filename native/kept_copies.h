// Copies on the disk, for those who want them to outlive Bloodcast: sealed, with the key where the system keeps passwords. Included by
// each system's part, which has the key and the pictures. The disk and the key may take a while, so a thread of its own waits for them.
#include "sealed.h"
#include <stdatomic.h>
#include <stdio.h>
#ifdef _WIN32
#include "windows/posix.h"
#else
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#define COPIES_SIGN "Bloodcast copies 1\n"
enum { COPIES_HEAD = sizeof COPIES_SIGN - 1, COPIES_MOST = 192 << 20 };
enum { COPIES_IDLE, COPIES_DONE, COPIES_NO_KEY, COPIES_FAILED, COPIES_BUSY, COPIES_DAMAGED };

// Takes the key from the system, or has it keep a new one with `make`. Returns 1, 0 when there is none, or -1 when it is not given out.
static int copies_key(uint8_t key[SEAL_KEY], bool make);
static void copies_forget_key(void);
static void copies_wake(void);

// One at a time: whoever starts it leaves it alone until `copies_state` is no longer COPIES_BUSY.
static struct { char path[1024]; uint8_t *bytes; size_t size, len; bool write; } copies;
static _Atomic int copies_state;

#ifdef _WIN32
#include "windows/copies_files.inc"
#else
static bool copies_write(void) {
    char half[1040];
    snprintf(half, sizeof half, "%s.new", copies.path);
    unlink(half);
    int fd = open(half, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    size_t at = 0;
    while (at < copies.size) {
        ssize_t n = write(fd, copies.bytes + at, copies.size - at);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        at += (size_t)n;
    }
    bool ok = at == copies.size && fsync(fd) == 0;
    if (close(fd) != 0 || !ok || rename(half, copies.path) != 0) { unlink(half); return false; }
    return true;
}

// Leaves `copies.bytes` empty when there is no such file.
static bool copies_read(void) {
    int fd = open(copies.path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return errno == ENOENT;
    struct stat about;
    bool ok = fstat(fd, &about) == 0 && S_ISREG(about.st_mode) && about.st_size <= COPIES_MOST;
    copies.size = ok ? (size_t)about.st_size : 0;
    copies.bytes = ok ? malloc(copies.size + 1) : NULL;
    size_t at = 0;
    while (copies.bytes && at < copies.size) {
        ssize_t n = read(fd, copies.bytes + at, copies.size - at);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        at += (size_t)n;
    }
    close(fd);
    return copies.bytes && at == copies.size;
}

static bool copies_delete(const char *name, const char *half) {
    bool gone = unlink(name) == 0 || errno == ENOENT;
    return (unlink(half) == 0 || errno == ENOENT) && gone;
}
#endif

static void copies_let_go(void) {
    free(copies.bytes);
    copies.bytes = NULL;
    copies.size = copies.len = 0;
}

static int copies_do(void) {
    uint8_t key[SEAL_KEY], nonce[SEAL_NONCE];
    if (copies.write) {
        if (copies_key(key, true) != 1) return COPIES_NO_KEY;
        uint8_t *sealed = malloc(COPIES_HEAD + copies.size + SEAL_MORE);
        if (!sealed || getentropy(nonce, sizeof nonce)) { free(sealed); return COPIES_FAILED; }
        memcpy(sealed, COPIES_SIGN, COPIES_HEAD);
        seal(key, nonce, copies.bytes, copies.size, sealed + COPIES_HEAD);
        free(copies.bytes);
        copies.bytes = sealed;
        copies.size += COPIES_HEAD + SEAL_MORE;
        return copies_write() ? COPIES_DONE : COPIES_FAILED;
    }
    if (!copies_read()) return COPIES_FAILED;
    if (!copies.bytes) return COPIES_DONE;
    int known = copies_key(key, false);
    if (known < 0) return COPIES_NO_KEY;
    uint8_t *open = known && copies.size > COPIES_HEAD && !memcmp(copies.bytes, COPIES_SIGN, COPIES_HEAD) ? unseal(key, copies.bytes + COPIES_HEAD, copies.size - COPIES_HEAD, &copies.len) : NULL;
    // Without its key, or damaged, the file is of no use to anybody any more.
    if (!open) return COPIES_DAMAGED;
    memmove(copies.bytes, open, copies.len);
    return COPIES_DONE;
}

// The keyring may ask the user before it forgets the key. Nobody waits for that but who wants a key next.
static pthread_mutex_t copies_keyring = PTHREAD_MUTEX_INITIALIZER;
static _Atomic bool copies_forgetting;
static void *copies_forget(void *unused) {
    (void)unused;
    pthread_mutex_lock(&copies_keyring);
    if (copies_forgetting) copies_forget_key();
    copies_forgetting = false;
    pthread_mutex_unlock(&copies_keyring);
    return NULL;
}

static void *copies_work(void *unused) {
    copies_forget(unused);
    int how = copies_do();
    if (copies.write || how != COPIES_DONE) copies_let_go();
    atomic_store(&copies_state, how);
    copies_wake();
    return NULL;
}

static uint64_t copies_start(const uint8_t *path, size_t len, bool write) {
    pthread_t thread;
    if (!len || len >= sizeof copies.path) { copies_let_go(); return 0; }
    memcpy(copies.path, path, len);
    copies.path[len] = 0;
    copies.write = write;
    atomic_store(&copies_state, COPIES_BUSY);
    if (pthread_create(&thread, NULL, copies_work, NULL) == 0) { pthread_detach(thread); return 1; }
    copies_let_go();
    atomic_store(&copies_state, COPIES_FAILED);
    return 0;
}

// Writes copies: `text`, and the pictures in `packed`, each with its length before it.
static uint64_t copies_keep(const uint8_t *path, size_t path_len, const uint8_t *text, size_t len, const uint8_t *packed, size_t more) {
    if (atomic_load(&copies_state) == COPIES_BUSY) return 0;
    copies_let_go();
    uint64_t size = len;
    if (sizeof size + len + more > COPIES_MOST - COPIES_HEAD - SEAL_MORE || !(copies.bytes = malloc(sizeof size + len + more))) return 0;
    memcpy(copies.bytes, &size, sizeof size);
    if (len) memcpy(copies.bytes + sizeof size, text, len);
    if (more) memcpy(copies.bytes + sizeof size + len, packed, more);
    copies.size = sizeof size + len + more;
    return copies_start(path, path_len, true);
}

// Begins to read them again. `bloodcast_copies_opened` has them once `bloodcast_copies_state` says that it is done.
uint64_t bloodcast_copies_open(const uint8_t *path, size_t len) {
    if (atomic_load(&copies_state) == COPIES_BUSY) return 0;
    copies_let_go();
    return copies_start(path, len, false);
}

// 4 while it is being written or read. Else, once, how that went: 1 done, 2 the key was not given out, 3 it did not work,
// 5 what was read is damaged. 0 is nothing new.
uint64_t bloodcast_copies_state(void) {
    int how = atomic_load(&copies_state);
    if (how != COPIES_BUSY) atomic_store(&copies_state, COPIES_IDLE);
    return (uint64_t)how;
}

// Where the text that was read is, and behind it the pictures. NULL when there is none.
static const uint8_t *copies_opened(size_t *len, const uint8_t **packed, size_t *more) {
    uint64_t size;
    if (atomic_load(&copies_state) == COPIES_BUSY || !copies.bytes || copies.len < sizeof size) return NULL;
    memcpy(&size, copies.bytes, sizeof size);
    if (size > copies.len - sizeof size) return NULL;
    *len = (size_t)size;
    *packed = copies.bytes + sizeof size + size;
    *more = copies.len - sizeof size - (size_t)size;
    return copies.bytes + sizeof size;
}

// Before Bloodcast quits: waits until it is written, but not for ever.
void bloodcast_copies_wait(void) {
    for (int i = 0; i < 300 && atomic_load(&copies_state) == COPIES_BUSY; i++) usleep(10000);
    for (int i = 0; i < 50 && copies_forgetting; i++) usleep(10000);
}

// Deletes them and their key. Returns 0 when the file cannot be deleted, and 2 while it is still being written or read.
uint64_t bloodcast_copies_drop(const uint8_t *path, size_t len) {
    char name[1024], half[1040];
    if (!len || len >= sizeof name) return 0;
    memcpy(name, path, len);
    name[len] = 0;
    snprintf(half, sizeof half, "%s.new", name);
    if (atomic_load(&copies_state) == COPIES_BUSY) return 2;
    atomic_store(&copies_state, COPIES_IDLE);
    copies_let_go();
    if (!copies_delete(name, half)) return 0;
    pthread_t thread;
    copies_forgetting = true;
    if (pthread_create(&thread, NULL, copies_forget, NULL) == 0) pthread_detach(thread);
    else copies_forget(NULL);
    return 1;
}
