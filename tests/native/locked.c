// Run naughty.c through the real Linux event loop, with only a made-up home and no desktop.
#include "../../native/linux/host.h"
#include "../../native/linux/talk.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/filter.h>
#include <linux/landlock.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>

uint64_t bloodcast_run_over(void);
uint64_t bloodcast_run_read(uint64_t run, uint64_t from, uint8_t *out, size_t cap);
void bloodcast_run_drop(uint64_t run);

const char *bloodcast_translated(const char *english, size_t *len) {
    *len = strlen(english);
    return english;
}

static void start(uint64_t talk, const char *grant, const char *expected, int code) {
    const char *own = bloodcast_home();
    char parts[8192], more[8192];
    int n = snprintf(parts, sizeof parts, "%s/extensions/naughty%c%s%c9%c%d%c", own, 0, own, 0, 0, getpid(), 0);
    int m = grant ? snprintf(more, sizeof more, "%c%s%s%c", grant[0], own, grant + 1, 0) : 0;
    assert((size_t)n < sizeof parts && (size_t)m < sizeof more);
    uint64_t run = bloodcast_talk_start(talk, (uint8_t *)more, m, (uint8_t *)parts, n, (uint8_t *)"yes", 3);
    assert(run);
    uint64_t over;
    while (!(over = bloodcast_run_over())) bloodcast_pump(100);
    char got[4096];
    size_t len = bloodcast_run_read(run, 0, (uint8_t *)got, sizeof got - 1);
    got[len] = 0;
    if (over != run * 256 + code || strcmp(got, expected)) {
        fprintf(stderr, "FAIL grant %s, code %d, got <%s>, expected <%s>\n", grant ?: "none", (int)(over % 256), got, expected);
        exit(1);
    }
    bloodcast_run_drop(run);
}

static int open_files(void) {
    int n = 0;
    for (int fd = 0; fd < 256; fd++) n += fcntl(fd, F_GETFD) >= 0;
    return n;
}

// Deny the probe in this test process so even a current kernel must take the refusal path.
static void without_landlock(void) {
    struct sock_filter code[] = {
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_landlock_create_ruleset, 0, 1),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | ENOSYS),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)
    };
    struct sock_fprog how = { .len = sizeof code / sizeof *code, .filter = code };
    assert(!prctl(PR_SET_NO_NEW_PRIVS, 1L, 0L, 0L, 0L));
    assert(!prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &how));
}

#define FINE "KEEPS ITS OWN\nREADS ITSELF\nWAS TOLD 3\nyes"
int main(void) {
    alarm(20);
    int fd = open("private.txt", O_RDONLY);
    assert(fd >= 0 && dup2(fd, 100) == 100);
    if (syscall(SYS_landlock_create_ruleset, NULL, 0, LANDLOCK_CREATE_RULESET_VERSION) >= 1) {
        start(0, NULL, FINE, 0);
        start(0, "r/../allowed", "read allowed\n" FINE, 0);
        start(0, "w/../allowed", "read allowed\nwrote allowed\n" FINE, 0);
        // Nothing of Bloodcast, nor what is around it.
        start(0, "w/extensions/other", FINE, 0);
        start(0, "w/..", FINE, 0);
        start(0, "w", FINE, 0);
        start(0, "r/secrets", FINE, 0);
        start(0, "r/../allowed/../own/secrets", FINE, 0);
        start(0, "r/alias", FINE, 0);
        assert(pread(fd, (char[4]){}, 4, 0) == 4);
        int before = open_files();
        for (int i = 0; i < 5; i++) start(0, NULL, FINE, 0);
        bloodcast_pump(100);
        assert(open_files() <= before);
        puts("PASS Linux extension lock, folder grants and secrets");

        uint64_t talk = bloodcast_talk_open();
        char parts[4096];
        int n = snprintf(parts, sizeof parts, "%s/extensions/naughty/kept%cone%ccat%c-%c", bloodcast_home(), 0, 0, 0, 0);
        assert((size_t)n < sizeof parts);
        bloodcast_talk_tool(talk, NULL, 0, (uint8_t *)parts, n);
        bloodcast_talk_script(talk, NULL, 0);
        while (!bloodcast_talk_ready(talk)) bloodcast_pump(100);
        start(talk, NULL, FINE "3\none-1\n", 0);
        bloodcast_talk_close(talk);
        puts("PASS Linux tool input and output and failed AppleScript");
    } else puts("SKIP Linux grants on a kernel without Landlock");
    without_landlock();
    start(0, NULL, "say Landlock / seccomp — Unavailable\n", 126);
    puts("PASS Linux refuses to run an extension without Landlock");
    return 0;
}
