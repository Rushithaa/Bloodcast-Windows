// Copies on the disk: what is written comes back, nobody else can read it, and what went wrong is told. Its folder is given.
#include "../../native/kept_copies.h"
#include <assert.h>

static int given = 1, forgotten, woken;
static bool there;
static uint8_t secret[SEAL_KEY] = { 7, 8, 9 };
static int copies_key(uint8_t key[SEAL_KEY], bool make) {
    if (given < 0) return -1;
    if (!there && !make) return 0;
    there = true;
    memcpy(key, secret, SEAL_KEY);
    return 1;
}
// A keyring that is locked asks the user first.
static _Atomic bool locked;
static void copies_forget_key(void) {
    while (locked) usleep(1000);
    there = false, forgotten++;
}
static void copies_wake(void) { woken++; }

static char path[1024];
static uint64_t ended(void) { bloodcast_copies_wait(); return bloodcast_copies_state(); }
static uint64_t keep(const char *text, const void *packed, size_t more) { return copies_keep((const uint8_t *)path, strlen(path), (const uint8_t *)text, strlen(text), packed, more); }
static uint64_t open_it(void) { return bloodcast_copies_open((const uint8_t *)path, strlen(path)); }

int main(int count, char **args) {
    assert(count == 2);
    snprintf(path, sizeof path, "%s/copies", args[1]);
    size_t len, more;
    const uint8_t *packed, *text;
    // Without a file there is nothing to read, and no key is made for that.
    assert(open_it() && ended() == COPIES_DONE && !copies_opened(&len, &packed, &more) && !there && bloodcast_copies_state() == COPIES_IDLE);
    struct { uint64_t size; char bytes[8]; } picture = { 8, "picture" };
    assert(keep("the copied text", &picture, sizeof picture) && ended() == COPIES_DONE && woken == 2);
    struct stat about;
    assert(stat(path, &about) == 0 && (about.st_mode & 0777) == 0600);
    char raw[4096];
    int fd = open(path, O_RDONLY);
    ssize_t n = read(fd, raw, sizeof raw);
    close(fd);
    assert(n > 0 && !memmem(raw, (size_t)n, "copied", 6) && !memmem(raw, (size_t)n, "picture", 7) && !memmem(raw, (size_t)n, secret, sizeof secret));
    assert(open_it() && ended() == COPIES_DONE && (text = copies_opened(&len, &packed, &more)));
    assert(len == 15 && !memcmp(text, "the copied text", 15) && more == sizeof picture && !memcmp(packed, &picture, more));
    // Written over, and the half of it that is written first does not stay.
    assert(keep("", NULL, 0) && ended() == COPIES_DONE && open_it() && ended() == COPIES_DONE && copies_opened(&len, &packed, &more) && len == 0 && more == 0);
    char half[1040];
    snprintf(half, sizeof half, "%s.new", path);
    assert(access(half, F_OK) != 0);
    // Without the key nothing is written, and the file stays.
    given = -1;
    assert(keep("more", NULL, 0) && ended() == COPIES_NO_KEY && open_it() && ended() == COPIES_NO_KEY && access(path, F_OK) == 0);
    given = 1;
    there = false;
    assert(open_it() && ended() == COPIES_DAMAGED);
    there = true;
    assert(keep("whole", NULL, 0) && ended() == COPIES_DONE);
    fd = open(path, O_RDWR);
    char sealed;
    assert(pread(fd, &sealed, 1, 40) == 1);
    sealed ^= 1;
    assert(pwrite(fd, &sealed, 1, 40) == 1 && close(fd) == 0 && open_it() && ended() == COPIES_DAMAGED && !copies_opened(&len, &packed, &more));
    assert(truncate(path, 5) == 0 && open_it() && ended() == COPIES_DAMAGED);
    // Somebody else's file behind a link is neither read nor written.
    unlink(path);
    char other[1040];
    snprintf(other, sizeof other, "%s.other", path);
    fd = open(other, O_WRONLY | O_CREAT, 0600);
    assert(write(fd, "theirs", 6) == 6 && close(fd) == 0 && symlink(other, path) == 0);
    assert(open_it() && ended() == COPIES_FAILED && keep("mine", NULL, 0) && ended() == COPIES_DONE);
    assert(stat(other, &about) == 0 && about.st_size == 6 && lstat(path, &about) == 0 && S_ISREG(about.st_mode));
    snprintf(half, sizeof half, "%s.new", path);
    fd = open(half, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    assert(fd >= 0 && write(fd, "half", 4) == 4 && close(fd) == 0);
    assert(bloodcast_copies_drop((const uint8_t *)path, strlen(path)) == 1 && access(path, F_OK) != 0 && access(half, F_OK) != 0);
    bloodcast_copies_wait();
    assert(forgotten == 1 && !there);
    assert(bloodcast_copies_drop((const uint8_t *)path, strlen(path)) == 1);
    bloodcast_copies_wait();
    // Nobody waits for a keyring that asks for its password, and copies that are wanted again meanwhile get a key that stays.
    there = locked = true;
    alarm(10);
    assert(bloodcast_copies_drop((const uint8_t *)path, strlen(path)) == 1 && there);
    assert(keep("again", NULL, 0) && bloodcast_copies_state() == COPIES_BUSY);
    locked = false;
    assert(ended() == COPIES_DONE && there && open_it() && ended() == COPIES_DONE && copies_opened(&len, &packed, &more) && len == 5);
    alarm(0);
    snprintf(path, sizeof path, "%s/nowhere/copies", args[1]);
    assert(keep("lost", NULL, 0) && ended() == COPIES_FAILED);
    puts("ok   kept copies come back, sealed, and only whole ones");
    return 0;
}
