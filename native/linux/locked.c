// A native extension runs once, with three descriptors, no inherited environment and no way to start a second program.
// The child applies a Landlock ruleset built on pinned files, then a seccomp allowlist. Failure at any step stops it.
#include "host.h"
#include "talk.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/audit.h>
#include <linux/close_range.h>
#include <linux/filter.h>
#include <linux/landlock.h>
#include <linux/openat2.h>
#include <linux/seccomp.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

// --- The files

// New kernels can have more rights than the headers we built with.
#define REFER (1ULL << 13)
#define TRUNCATE (1ULL << 14)
#define IOCTL_DEV (1ULL << 15)
#define READS (LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR)
#define WRITES (LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE | \
                LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_REG | REFER | TRUNCATE)

static bool allow(int rules, int fd, uint64_t rights) {
    struct landlock_path_beneath_attr path = { .allowed_access = rights, .parent_fd = fd };
    return !syscall(SYS_landlock_add_rule, rules, LANDLOCK_RULE_PATH_BENEATH, &path, 0);
}

static bool path_of(int fd, char out[PATH_MAX]) {
    char link[64];
    snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
    ssize_t n = readlink(link, out, PATH_MAX);
    if (n <= 0 || n >= PATH_MAX) return false;
    out[n] = 0;
    return !strstr(out, " (deleted)");
}

static bool below(const char *path, const char *parent) {
    size_t n = strlen(parent);
    return n == 1 || (!strncmp(path, parent, n) && (!path[n] || path[n] == '/'));
}

// Whether something in the tree at `path` could be started by the system, a shell or the desktop by itself: hidden files of the home
// folder, and all that is not where people keep files. In step with `starts_things` in src/commands/bounds.blood.
static bool starts_things(const char *path) {
    char home[PATH_MAX];
    if (!realpath(bloodcast_home(), home) || below(home, path)) return true;
    if (below(path, home)) {
        const char *rest = path + strlen(home) + 1;
        return *rest == '.' || below(rest, "bin") || below(rest, "Applications");
    }
    static const char *const files[] = { "/home", "/tmp", "/media", "/mnt", "/srv", "/run/media", NULL };
    for (int i = 0; files[i]; i++) if (below(path, files[i])) return false;
    return true;
}

// Landlock grants a whole tree. Decline a grant that overlaps `own`, the folder of Bloodcast, in either direction: the program could
// rewrite what it needs, or the program of another extension.
// Read the path back from the very descriptor we grant, so spelling, .. and aliases cannot change the comparison.
static bool grant(int rules, const char *name, const char *own, uint64_t rights, bool system) {
    struct open_how how = { .flags = O_PATH | O_CLOEXEC, .resolve = system ? 0 : RESOLVE_NO_SYMLINKS };
    if (!system) how.flags |= O_DIRECTORY;
    int fd = (int)syscall(SYS_openat2, AT_FDCWD, name, &how, sizeof how);
    if (fd < 0) return errno == ENOENT || errno == ENOTDIR || errno == ELOOP || errno == EACCES;
    char path[PATH_MAX];
    bool ok = path_of(fd, path);
    if (ok && !below(path, own) && !below(own, path) &&
        (system || (!below(path, "/proc") && !below(path, "/dev") && !below(path, "/sys")))) {
        ok = allow(rules, fd, !system && starts_things(path) ? rights & READS : rights);
    }
    close(fd);
    return ok;
}

static bool files(int rules, int folder, int kept, int program, char **more, uint64_t writes) {
    char own[PATH_MAX], secrets[PATH_MAX + 8];
    if (!path_of(folder, own)) return false;
    char *id = strrchr(own, '/');
    if (!id) return false;
    *id = 0;
    char *extensions = strrchr(own, '/');
    if (!extensions || strcmp(extensions, "/extensions")) return false;
    *extensions = 0;
    snprintf(secrets, sizeof secrets, "%s/secrets", own);
    struct stat st;
    if (lstat(secrets, &st) ? errno != ENOENT : !S_ISDIR(st.st_mode)) return false;
    if (!allow(rules, folder, READS) || !allow(rules, kept, READS | writes) ||
        !allow(rules, program, LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_READ_FILE)) return false;
    static const char *const libs[] = { "/lib", "/lib64", "/usr/lib", "/usr/lib64", "/usr/share/zoneinfo", "/usr/share/locale", NULL };
    static const char *const needs[] = { "/etc/ld.so.cache", "/etc/localtime", "/dev/null", "/dev/random", "/dev/urandom", NULL };
    for (int i = 0; libs[i]; i++) if (!grant(rules, libs[i], own, READS, true)) return false;
    for (int i = 0; needs[i]; i++) if (!grant(rules, needs[i], own, LANDLOCK_ACCESS_FS_READ_FILE, true)) return false;
#if defined(__aarch64__)
    const char *loader = "/lib/ld-linux-aarch64.so.1";
#else
    const char *loader = "/lib64/ld-linux-x86-64.so.2";
#endif
    if (!grant(rules, loader, own, LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_READ_FILE, true)) return false;
    for (; *more; more++) {
        char *p = *more;
        if ((*p != 'r' && *p != 'w') || p[1] != '/' || !p[2]) continue;
        if (!grant(rules, p + 1, own, READS | (*p == 'w' ? writes : 0), false)) return false;
    }
    return true;
}

static int rules_for(int folder, int kept, int program, char **more) {
    long abi = syscall(SYS_landlock_create_ruleset, NULL, 0, LANDLOCK_CREATE_RULESET_VERSION);
    if (abi < 1) return -1;
    uint64_t rights = REFER - 1; // Every right in ABI 1, including ones we never grant such as MAKE_SYM.
    if (abi >= 2) rights |= REFER;
    if (abi >= 3) rights |= TRUNCATE;
    if (abi >= 5) rights |= IOCTL_DEV;
    struct landlock_ruleset_attr how = { .handled_access_fs = rights };
    int rules = (int)syscall(SYS_landlock_create_ruleset, &how, sizeof how, 0);
    if (rules < 0) return -1;
    if (files(rules, folder, kept, program, more, rights & WRITES)) return rules;
    close(rules);
    return -1;
}

// --- What a program can ask the kernel to do

#if defined(__x86_64__)
#define MACHINE AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define MACHINE AUDIT_ARCH_AARCH64
#else
#error Unsupported Linux architecture for extensions
#endif
#define LOAD(field) BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, field))
#define IS(value, yes, no) BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, value, yes, no)
#define RETURN(value) BPF_STMT(BPF_RET | BPF_K, value)
#define OK(name) IS(SYS_##name, 0, 1), RETURN(SECCOMP_RET_ALLOW)
#define DENY RETURN(SECCOMP_RET_ERRNO | EPERM)

static int filter(void) {
    static struct sock_filter code[] = {
        LOAD(arch), IS(MACHINE, 1, 0), RETURN(SECCOMP_RET_KILL_PROCESS),
        LOAD(nr), IS(SYS_execveat, 0, 1), RETURN(SECCOMP_RET_USER_NOTIF), IS(SYS_fchmod, 0, 1), RETURN(SECCOMP_RET_USER_NOTIF),
        // Older Landlock does not cover truncate. Do not let a read-only open truncate a file.
        IS(SYS_openat, 0, 6), LOAD(args[2]),
        BPF_STMT(BPF_ALU | BPF_AND | BPF_K, O_TRUNC | O_ACCMODE),
        IS(O_TRUNC, 1, 0), IS(O_TRUNC | O_ACCMODE, 0, 1), DENY, RETURN(SECCOMP_RET_ALLOW),
        // glibc asks for the current stack limit when starting.
        IS(SYS_prlimit64, 0, 8), LOAD(args[0]), IS(0, 0, 5), LOAD(args[2]), IS(0, 0, 3),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[2]) + 4),
        IS(0, 0, 1), RETURN(SECCOMP_RET_ALLOW), DENY,
        OK(read), OK(write), OK(readv), OK(writev), OK(pread64), OK(pwrite64), OK(lseek), OK(close),
        OK(fstat), OK(newfstatat), OK(statx), OK(getdents64), OK(getcwd), OK(faccessat), OK(faccessat2),
        OK(mkdirat), OK(unlinkat), OK(renameat), OK(renameat2), OK(ftruncate), OK(fsync), OK(fdatasync),
        OK(brk), OK(mmap), OK(mprotect), OK(munmap), OK(mremap), OK(madvise), OK(msync),
        OK(futex), OK(set_tid_address), OK(set_robust_list), OK(rseq), OK(sched_yield), OK(sched_getaffinity),
        OK(rt_sigaction), OK(rt_sigprocmask), OK(rt_sigreturn), OK(sigaltstack),
        OK(getpid), OK(gettid), OK(getppid), OK(getuid), OK(geteuid), OK(getgid), OK(getegid),
        OK(clock_gettime), OK(gettimeofday), OK(clock_nanosleep), OK(nanosleep), OK(getrandom),
        OK(ppoll), OK(pselect6), OK(uname), OK(getrusage), OK(exit), OK(exit_group),
        OK(sendmsg), // For handing off the listener. No socket remains open across exec.
#ifdef __x86_64__
        OK(arch_prctl), OK(access), OK(stat), OK(lstat), OK(poll), OK(time), OK(getrlimit),
        OK(mkdir), OK(rmdir), OK(unlink), OK(rename),
#endif
        DENY
    };
    struct sock_fprog program = { .len = sizeof code / sizeof *code, .filter = code };
    return (int)syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_NEW_LISTENER, &program);
}

// A file that is written anew gets the rights of the one before it. The number is looked up over there, and only one that is open for
// writing counts: Landlock let it be opened, and a file that may only be read keeps its rights. None becomes a program: a note that came from
// a stick is often called one, and is none afterwards.
static bool sets_rights(int listener, const struct seccomp_notif *ask) {
    mode_t mode = (mode_t)ask->data.args[1];
    if (mode & ~0777u) return false;
    char path[64];
    snprintf(path, sizeof path, "/proc/%u/fdinfo/%u", ask->pid, (unsigned)ask->data.args[0]);
    char *info = bloodcast_read_file(path, NULL), *flags = info ? strstr(info, "flags:") : NULL;
    unsigned long how = flags ? strtoul(flags + 6, NULL, 8) & O_ACCMODE : O_RDONLY;
    free(info);
    // There is a fourth way, neither reading nor writing, which Landlock never looks at.
    if (how != O_WRONLY && how != O_RDWR) return false;
    snprintf(path, sizeof path, "/proc/%u/fd/%u", ask->pid, (unsigned)ask->data.args[0]);
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    struct stat st;
    // While it still waits for us, the process is the one that asked.
    bool ok = fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && !ioctl(listener, SECCOMP_IOCTL_NOTIF_ID_VALID, &ask->id) && ((st.st_mode & 07777) == mode || !fchmod(fd, mode & 0666));
    if (fd >= 0) close(fd);
    return ok;
}

typedef struct { int fd; bool started; } Listener;

// The initial execveat is still in trusted single-threaded code, with a pinned program and an empty path.
// Let just that call through. All further ones fail, even for the loader itself.
static void asked(void *data) {
    Listener *l = data;
    struct pollfd ready = { .fd = l->fd, .events = POLLIN };
    struct seccomp_notif ask = {};
    if (poll(&ready, 1, 0) < 1) return;
    if (ready.revents & POLLIN) {
        if (ioctl(l->fd, SECCOMP_IOCTL_NOTIF_RECV, &ask)) return;
        struct seccomp_notif_resp answer = { .id = ask.id, .error = -EPERM };
        bool known = ask.data.arch == MACHINE;
        if (known && ask.data.nr == SYS_execveat && !l->started) {
            l->started = true;
            answer.error = 0, answer.flags = SECCOMP_USER_NOTIF_FLAG_CONTINUE;
        } else if (known && ask.data.nr == SYS_fchmod && l->started && sets_rights(l->fd, &ask)) answer.error = 0;
        ioctl(l->fd, SECCOMP_IOCTL_NOTIF_SEND, &answer);
        return;
    }
    // Nobody is left who could ask.
    bloodcast_unwatch(l->fd);
    close(l->fd);
    free(l);
}

typedef union { struct cmsghdr header; char room[CMSG_SPACE(sizeof(int))]; } Control;

static void listen_once(void *data) {
    int socket = (int)(intptr_t)data;
    Control control = {};
    char byte;
    struct iovec part = { &byte, 1 };
    struct msghdr msg = { .msg_iov = &part, .msg_iovlen = 1, .msg_control = &control, .msg_controllen = sizeof control };
    ssize_t n = recvmsg(socket, &msg, MSG_CMSG_CLOEXEC | MSG_DONTWAIT);
    if (n < 0 && (errno == EINTR || errno == EAGAIN)) return;
    bloodcast_unwatch(socket);
    close(socket);
    struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
    if (n != 1 || !c || c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS || c->cmsg_len != CMSG_LEN(sizeof(int))) return;
    int fd;
    memcpy(&fd, CMSG_DATA(c), sizeof fd);
    Listener *l = calloc(1, sizeof *l);
    if (!l) abort();
    l->fd = fd;
    bloodcast_watch(fd, asked, l);
}

static bool hand_over(int socket, int fd) {
    Control control = {};
    char byte = 0;
    struct iovec part = { &byte, 1 };
    struct msghdr msg = { .msg_iov = &part, .msg_iovlen = 1, .msg_control = &control, .msg_controllen = sizeof control };
    struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(sizeof fd);
    memcpy(CMSG_DATA(c), &fd, sizeof fd);
    bool sent = sendmsg(socket, &msg, MSG_NOSIGNAL) == 1;
    close(fd);
    close(socket);
    return sent;
}

static _Noreturn void failed(const char *line) {
    ssize_t n = write(1, line, strlen(line));
    (void)n;
    _exit(126);
}

// Its own program, or for an extension that is only a recipe the one of Bloodcast that follows recipes.
static int program_of(int folder) {
    int own = openat(folder, "run", O_PATH | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (own >= 0 || errno != ENOENT || fstatat(folder, "recipe.txt", &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode)) return own;
    char *path = bloodcast_own_file("recipe");
    if (path) own = open(path, O_PATH | O_CLOEXEC);
    free(path);
    return own;
}

// --- A tool in the same lock

#define FORBID(name) IS(SYS_##name, 0, 1), DENY

// A tool may need more of the kernel than our own programs, such as threads. It gets no line to anybody, no other process and nothing
// that could lead out of its files.
static bool tool_filter(void) {
    static struct sock_filter code[] = {
        LOAD(arch), IS(MACHINE, 1, 0), RETURN(SECCOMP_RET_KILL_PROCESS),
        LOAD(nr),
#ifdef __x86_64__
        // The other numbers of the same machine.
        BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, 0x40000000, 0, 1), DENY,
        FORBID(fork), FORBID(vfork),
#endif
        FORBID(socket), FORBID(socketpair), FORBID(connect), FORBID(bind), FORBID(listen), FORBID(accept), FORBID(accept4), FORBID(sendto), FORBID(sendmsg), FORBID(sendmmsg),
        FORBID(io_uring_setup), FORBID(io_uring_enter), FORBID(io_uring_register), FORBID(kill), FORBID(tkill), FORBID(pidfd_send_signal), FORBID(pidfd_open), FORBID(pidfd_getfd),
        FORBID(ptrace), FORBID(process_vm_readv), FORBID(process_vm_writev), FORBID(unshare), FORBID(setns), FORBID(mount), FORBID(umount2), FORBID(pivot_root), FORBID(chroot),
        FORBID(open_by_handle_at), FORBID(bpf), FORBID(perf_event_open), FORBID(userfaultfd), FORBID(keyctl), FORBID(add_key), FORBID(request_key), FORBID(personality),
        FORBID(shmget), FORBID(shmat), FORBID(msgget), FORBID(semget), FORBID(mq_open), FORBID(symlinkat), FORBID(linkat), FORBID(mknodat), FORBID(fchmod), FORBID(fchmodat),
#ifdef __x86_64__
        FORBID(symlink), FORBID(link), FORBID(mknod), FORBID(chmod), FORBID(truncate),
#endif
        // A C library that hears this of the newer call takes the older one, which can be looked at.
        IS(SYS_clone3, 0, 1), RETURN(SECCOMP_RET_ERRNO | ENOSYS),
        // Without a thread that shares its memory it would be another program.
        IS(SYS_clone, 0, 4), LOAD(args[0]), BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, 0x10000, 0, 1), RETURN(SECCOMP_RET_ALLOW), DENY,
        RETURN(SECCOMP_RET_ALLOW)
    };
    struct sock_fprog program = { .len = sizeof code / sizeof *code, .filter = code };
    return !syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, 0, &program);
}

// One of the folders or files that a tool gets. One that is not there is passed over.
static bool grant_to_tool(int rules, const char *name, const char *own, const char *kept, uint64_t rights) {
    struct open_how how = { .flags = O_PATH | O_CLOEXEC, .resolve = RESOLVE_NO_SYMLINKS };
    int fd = (int)syscall(SYS_openat2, AT_FDCWD, name + 1, &how, sizeof how);
    if (fd < 0) return true;
    char path[PATH_MAX];
    struct stat st;
    bool ok = path_of(fd, path) && !fstat(fd, &st), ours = ok && !strcmp(path, kept);
    if (ok && (ours || (!below(path, own) && !below(own, path) && !below(path, "/proc") && !below(path, "/dev") && !below(path, "/sys")))) {
        if (*name != 'w' || (!ours && starts_things(path))) rights &= READS;
        if (!S_ISDIR(st.st_mode)) rights &= LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE | TRUNCATE;
        ok = allow(rules, fd, rights);
    }
    close(fd);
    return ok;
}

// `bloodcast --tool wKEPT rFOLDER ... -- NAME WORDS...`, in `kept` of the extension: locks itself in and becomes that tool.
bool bloodcast_tool_locked(void) {
    if (!bloodcast_started_as("--tool")) return false;
    size_t len = 0;
    char *line = bloodcast_read_file("/proc/self/cmdline", &len), *word[210], **tool = NULL;
    size_t n = 0;
    for (size_t at = 0; line && at < len && n < 209; at += strlen(line + at) + 1) word[n++] = line + at;
    word[n] = NULL;
    for (size_t i = 2; i < n && !tool; i++) if (!strcmp(word[i], "--")) tool = word + i + 1;
    char own[PATH_MAX], kept[PATH_MAX];
    if (!tool || !*tool || strchr(*tool, '/') || *word[2] != 'w' || !realpath(word[2] + 1, kept)) _exit(126);
    snprintf(own, sizeof own, "%s", kept);
    for (int up = 0; up < 3; up++) { char *cut = strrchr(own, '/'); if (!cut || cut == own) _exit(126); *cut = 0; }
    long abi = syscall(SYS_landlock_create_ruleset, NULL, 0, LANDLOCK_CREATE_RULESET_VERSION);
    uint64_t rights = REFER - 1;
    if (abi >= 2) rights |= REFER;
    if (abi >= 3) rights |= TRUNCATE;
    if (abi >= 5) rights |= IOCTL_DEV;
    struct landlock_ruleset_attr how = { .handled_access_fs = rights };
    // Without the right to shorten a file in the rules, one that it may only read could be emptied.
    int rules = abi < 3 ? -1 : (int)syscall(SYS_landlock_create_ruleset, &how, sizeof how, 0);
    if (rules < 0) _exit(126);
    static const char *const system[] = { "/usr", "/bin", "/sbin", "/lib", "/lib64", "/etc/ssl", "/etc/pki/tls/openssl.cnf", "/etc/pki/tls/openssl.d", "/etc/crypto-policies", "/etc/ld.so.cache", "/etc/localtime", "/etc/alternatives", "/dev/random", "/dev/urandom", NULL };
    bool ok = true;
    for (int i = 0; ok && system[i]; i++) {
        struct stat st;
        if (stat(system[i], &st)) continue;
        ok = grant(rules, system[i], own, S_ISDIR(st.st_mode) ? READS | LANDLOCK_ACCESS_FS_EXECUTE : LANDLOCK_ACCESS_FS_READ_FILE, true);
    }
    ok = ok && grant(rules, "/dev/null", own, LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE, true);
    for (char **one = word + 2; ok && one < tool - 1; one++) if ((**one == 'r' || **one == 'w') && (*one)[1] == '/') ok = grant_to_tool(rules, *one, own, kept, READS | (rights & WRITES));
    struct rlimit files = { 256 << 20, 256 << 20 };
    if (!ok || setrlimit(RLIMIT_CORE, &(struct rlimit){}) || setrlimit(RLIMIT_FSIZE, &files) || prctl(PR_SET_PDEATHSIG, SIGKILL) || syscall(SYS_close_range, 3u, ~0u, CLOSE_RANGE_CLOEXEC) ||
        prctl(PR_SET_NO_NEW_PRIVS, 1L, 0L, 0L, 0L) || syscall(SYS_landlock_restrict_self, rules, 0) || !tool_filter()) _exit(126);
    char home[PATH_MAX + 8];
    snprintf(home, sizeof home, "HOME=%s", bloodcast_home());
    char *env[] = { home, "LANG=C.UTF-8", "PATH=/usr/bin:/bin:/usr/sbin:/sbin:/usr/local/bin", NULL };
    static const char *const dirs[] = { "/usr/bin", "/bin", "/usr/sbin", "/sbin", "/usr/local/bin", NULL };
    for (int i = 0; dirs[i]; i++) {
        char path[300];
        if (snprintf(path, sizeof path, "%s/%s", dirs[i], *tool) < (int)sizeof path) execve(path, tool, env);
    }
    _exit(127);
}

uint64_t bloodcast_locked(int folder, int kept, int in, char **argv, char **more) {
    int program = program_of(folder);
    struct stat st;
    if (program < 0) return 0;
    if (fstat(program, &st) || !S_ISREG(st.st_mode)) { close(program); return 0; }
    int out = memfd_create("rows", MFD_CLOEXEC), pair[2];
    if (out < 0 || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair)) {
        if (out >= 0) close(out);
        close(program);
        return 0;
    }
    int rules = rules_for(folder, kept, program, more);
    char *unavailable = W("Unavailable");
    char *why = bloodcast_format("say Landlock / seccomp — %s\n", unavailable);
    char *failed_start = W("Could not start it. Try again");
    char *start_error = bloodcast_format("say %s\n", failed_start);
    free(failed_start);
    char *home = bloodcast_format("HOME=%s", bloodcast_home());
    char *env[] = { home, "LANG=C.UTF-8", NULL };
    free(unavailable);
    pid_t pid = fork();
    if (!pid) {
        // Nothing from the desktop, including a socket or a directory descriptor, can go through exec.
        struct rlimit limit = { 64 << 20, 64 << 20 }, held = { 512 << 20, 512 << 20 };
        if (dup2(out, 1) < 0) _exit(126);
        if (rules < 0 || setpgid(0, 0) || prctl(PR_SET_PDEATHSIG, SIGKILL) ||
            setrlimit(RLIMIT_CORE, &(struct rlimit){}) || setrlimit(RLIMIT_FSIZE, &limit) || setrlimit(RLIMIT_DATA, &held) ||
            dup2(in, 0) < 0 || fchdir(kept) || close(2) || open("/dev/null", O_WRONLY) != 2 ||
            syscall(SYS_close_range, 3u, ~0u, CLOSE_RANGE_CLOEXEC) ||
            prctl(PR_SET_NO_NEW_PRIVS, 1L, 0L, 0L, 0L) || syscall(SYS_landlock_restrict_self, rules, 0)) failed(why);
        int listener = filter();
        if (listener < 0 || !hand_over(pair[1], listener)) failed(why);
        syscall(SYS_execveat, program, "", argv, env, AT_EMPTY_PATH);
        failed(start_error);
    }
    free(start_error);
    free(home);
    free(why);
    if (rules >= 0) close(rules);
    close(program);
    close(pair[1]);
    if (pid < 0) { close(pair[0]); close(out); return 0; }
    setpgid(pid, pid);
    bloodcast_watch(pair[0], listen_once, (void *)(intptr_t)pair[0]);
    return bloodcast_follow_extension(pid, out);
}
