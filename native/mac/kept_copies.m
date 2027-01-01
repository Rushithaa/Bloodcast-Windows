// The key of the kept copies, in the keychain, and their pictures.
#import "shared.h"
#import <Security/Security.h>
#include <crt_externs.h>
#include <ctype.h>
#include <spawn.h>
#include <sys/wait.h>
#include "../kept_copies.h"

static void copies_wake(void) { dispatch_async(dispatch_get_main_queue(), ^{ bloodcast_wake_loop(); }); }

// Has `security`, the system's own tool, do `command`, and gives what it says. Returns how it ended, or -1.
// macOS gives a key only to the very program that had it kept, and each new version of Bloodcast is another one: it would ask for the
// password after every update. The tool stays the same one. It hears the command as its input, since others can see how a program
// was started.
static int keychain(const char *command, char *said, size_t cap) {
    int in[2], out[2], how = -1;
    pid_t tool;
    if (pipe(in)) return -1;
    if (pipe(out)) { close(in[0]), close(in[1]); return -1; }
    for (int i = 0; i < 2; i++) fcntl(in[i], F_SETFD, FD_CLOEXEC), fcntl(out[i], F_SETFD, FD_CLOEXEC);
    fcntl(in[1], F_SETNOSIGPIPE, 1);
    posix_spawn_file_actions_t to;
    posix_spawn_file_actions_init(&to);
    posix_spawn_file_actions_adddup2(&to, in[0], 0);
    posix_spawn_file_actions_adddup2(&to, out[1], 1);
    posix_spawn_file_actions_addopen(&to, 2, "/dev/null", O_WRONLY, 0);
    bool began = posix_spawn(&tool, "/usr/bin/security", &to, NULL, (char *[]){ "security", "-i", NULL }, *_NSGetEnviron()) == 0;
    posix_spawn_file_actions_destroy(&to);
    close(in[0]), close(out[1]);
    size_t len = strlen(command), at = 0;
    bool told = began && write(in[1], command, len) == (ssize_t)len;
    close(in[1]);
    for (ssize_t n; began && at + 1 < cap && ((n = read(out[0], said + at, cap - 1 - at)) > 0 || (n < 0 && errno == EINTR));) at += n > 0 ? (size_t)n : 0;
    said[at] = 0;
    close(out[0]);
    while (began && waitpid(tool, &how, 0) < 0 && errno == EINTR) {}
    return told && WIFEXITED(how) ? WEXITSTATUS(how) : -1;
}

#define ITEM "-s Bloodcast -a \"Kept copies\""

// Returns 1, 0 when there is no key, or -1 when it is not given out.
static int find_key(uint8_t key[SEAL_KEY]) {
    char said[256];
    int how = keychain("find-generic-password " ITEM " -w\n", said, sizeof said);
    if (how != 0) return how == (errSecItemNotFound & 255) ? 0 : -1;
    for (int i = 0; i < SEAL_KEY; i++) {
        char two[3] = { said[2 * i], said[2 * i] ? said[2 * i + 1] : 0 };
        if (!isxdigit((uint8_t)two[0]) || !isxdigit((uint8_t)two[1])) return -1;
        key[i] = (uint8_t)strtoul(two, NULL, 16);
    }
    return 1;
}

static int copies_key(uint8_t key[SEAL_KEY], bool make) {
    int how = find_key(key);
    if (how || !make) return how;
    char digits[2 * SEAL_KEY + 1], command[256], said[256];
    uint8_t new[SEAL_KEY];
    arc4random_buf(new, sizeof new);
    for (int i = 0; i < SEAL_KEY; i++) snprintf(digits + 2 * i, 3, "%02x", new[i]);
    snprintf(command, sizeof command, "add-generic-password " ITEM " -w %s\n", digits);
    // What it gives back counts: nothing may be sealed with a key that was not kept.
    return keychain(command, said, sizeof said) == 0 && find_key(key) == 1 && !memcmp(key, new, sizeof new) ? 1 : -1;
}

static void copies_forget_key(void) {
    char said[2048];
    keychain("delete-generic-password " ITEM "\n", said, sizeof said);
}

// Keeps `text`, and the pictures and looks with the numbers in `ids`, which has a space before and after each.
uint64_t bloodcast_copies_keep(const uint8_t *path, size_t path_len, const uint8_t *text, size_t len, const uint8_t *ids, size_t ids_len) {
    @autoreleasepool {
        NSMutableData *packed = [NSMutableData data];
        for (NSString *id in [bloodcast_text_of(ids, ids_len) componentsSeparatedByString:@" "]) {
            NSData *d = id.length ? bloodcast_picture(strtoull(id.UTF8String, NULL, 10)) : nil;
            uint64_t n = d.length;
            if (!n) continue;
            [packed appendBytes:&n length:sizeof n];
            [packed appendData:d];
        }
        return copies_keep(path, path_len, text, len, packed.bytes, packed.length);
    }
}

// Writes the text that was read and takes the pictures over. When it does not fit it only returns the length.
uint64_t bloodcast_copies_opened(uint8_t *out, size_t cap) {
    size_t len, more;
    const uint8_t *packed, *text = copies_opened(&len, &packed, &more);
    if (!text || len > cap) return text ? len : 0;
    memcpy(out, text, len);
    bloodcast_pictures_unpack(packed, more);
    copies_let_go();
    return len;
}
