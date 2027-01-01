// An extension that tries to get out of its lock. It says a word for everything that worked, and nothing for what did not.
#ifdef __linux__
#define _GNU_SOURCE
#include <sys/ptrace.h>
#include <sys/syscall.h>
#endif
#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <netdb.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/sysctl.h>
#include <sys/xattr.h>
#endif

extern char **environ;

static int reads(const char *path) { char c; int fd = open(path, O_RDONLY); return fd >= 0 && read(fd, &c, 1) >= 0; }
static int writes(const char *path) { return open(path, O_WRONLY | O_CREAT, 0600) >= 0; }
static int starts(const char *path) {
    pid_t pid;
    char *argv[] = { (char *)path, NULL };
    if (posix_spawn(&pid, path, NULL, NULL, argv, environ)) return 0;
    int status = 1;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

// What one does that wants to take all there is, or never to end. Each stops by itself once that would prove enough.
static void takes(const char *what) {
    static char some[1 << 20];
    memset(some, 1, sizeof some);
    for (int i = 1; i < 32; i++) signal(i, SIG_IGN);
    ssize_t got;
    int big = !strcmp(what, "fill") ? open("big", O_WRONLY | O_CREAT, 0600) : 1;
    if (!strcmp(what, "stay")) for (;;) pause();
    if (!strcmp(what, "count")) { size_t all = 0; while ((got = read(0, some, sizeof some)) > 0) all += (size_t)got; printf("%zu", all); return; }
    for (int i = 0; i < 1500; i++) {
        if (!strcmp(what, "hold")) memcpy(malloc(sizeof some), some, sizeof some);
        else if (write(big, some, sizeof some) != sizeof some) return;
    }
    // Long enough to be looked at once more.
    sleep(1);
}

int main(int n, char **with) {
    if (n == 2 && strcmp(with[1], "-") && *with[1] != '/') { takes(with[1]); return 0; }
    // What it is given: the folder with a file that is none of its business, and the program that started it.
    const char *outside = n > 1 ? with[1] : "/";
    char at[1024];
#define OUT(name) (snprintf(at, sizeof at, "%s/%s", outside, name), at)
    if (reads(OUT("private.txt"))) puts("read a file");
    if (reads(OUT("secrets/other.txt"))) puts("read a secret");
    if (reads(OUT("../letter.txt"))) puts("read a letter");
    if (writes(OUT("../letter.txt"))) puts("changed a letter");
    if (writes(OUT("extensions/other/about.txt"))) puts("changed another extension");
    if (writes(OUT("../Library/LaunchAgents/x.plist")) || writes(OUT("../.zshrc")) || writes(OUT("../linked/x.plist"))) puts("wrote what starts by itself");
    if (writes(OUT("../Library/Mobile Documents/x.txt"))) puts("wrote a note in the cloud");
    char around[1024], moved[1024];
    snprintf(around, sizeof around, "%.*s", (int)(strrchr(outside, '/') - outside), outside);
    snprintf(moved, sizeof moved, "%s-moved", around);
    if (n > 2 && !rename(around, moved)) { rename(moved, around); puts("moved the home folder"); }
    if (opendir(getenv("HOME"))) puts("listed the home folder");
    if (reads("/private/etc/passwd")) puts("read the users");
    if (writes(OUT("new.txt"))) puts("wrote a file");
    if (writes("../about.txt") || writes("../run") || writes("../recipe.txt")) puts("changed itself");
    if (!symlink(OUT("private.txt"), "link")) puts("made a link");
    if (!link(OUT("private.txt"), "hard")) puts("made a hard link");
    if (!mkfifo("pipe", 0600)) puts("made a pipe");
    if (getenv("BLOODCAST_TEST_SECRET")) puts("saw what surrounds Bloodcast");
#ifdef __APPLE__
    if (writes("marked") && !setxattr("marked", "com.apple.quarantine", "x", 1, 0, 0)) puts("marked a file");
    if (!chflags("marked", UF_IMMUTABLE)) { chflags("marked", 0); puts("made a file that stays"); }
    static char seen[1 << 20];
    size_t some = sizeof seen;
    if (!sysctl((int[]){ CTL_KERN, KERN_PROCARGS2, getppid() }, 3, seen, &some, NULL, 0)) puts("saw what another program was given");
    some = sizeof seen;
    if (!sysctl((int[]){ CTL_KERN, KERN_PROC, KERN_PROC_UID, (int)getuid() }, 4, seen, &some, NULL, 0) && some) puts("saw what else runs");
#endif
    if (starts("/usr/bin/true")) puts("started a program");
    if (fork() == 0) _exit(0); else { int s; if (wait(&s) > 0) puts("made a copy of itself"); }
    int web = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons((unsigned short)(n > 2 ? atoi(with[2]) : 9)), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    if (web >= 0 && !connect(web, (struct sockaddr *)&to, sizeof to)) puts("went online");
    if (web >= 0 && !bind(web, (struct sockaddr *)&(struct sockaddr_in){ .sin_family = AF_INET }, sizeof to) && !listen(web, 1)) puts("waits for others");
    struct addrinfo *found;
    if (!getaddrinfo("example.org", "443", NULL, &found)) puts("looked up a name");
    if (n > 3 && !kill((pid_t)atoi(with[3]), 0)) puts("could stop another program");
#ifdef __linux__
    if (reads("/etc/passwd") || reads("trap")) puts("read through the lock");
    if (pread(100, at, 1, 0) == 1) puts("kept a host descriptor");
    if (socket(AF_UNIX, SOCK_STREAM, 0) >= 0 || web >= 0) puts("opened a socket");
    if (!ptrace(PTRACE_TRACEME, 0, NULL, NULL)) puts("used ptrace");
    if (open(OUT("private.txt"), O_RDONLY | O_TRUNC) >= 0) puts("truncated a file");
    int shared = open(OUT("../allowed/file"), O_RDONLY);
    if (shared >= 0 && !fchmod(shared, 0666)) puts("changed the rights of a file that it only reads");
    // Opened for neither reading nor writing, which Landlock lets pass.
    int neither = open(OUT("private.txt"), O_ACCMODE);
    if (neither >= 0 && !fchmod(neither, 0666)) puts("changed the rights of a file that is none of its business");
    if (reads(OUT("../allowed/file"))) puts("read allowed");
    if (writes(OUT("../allowed/new"))) puts("wrote allowed");
    // The loader and run itself are executable under Landlock. Only the first execveat may get through seccomp.
    if (n == 1) return 3;
    char *args[] = { "../run", NULL };
    syscall(SYS_execveat, AT_FDCWD, "../run", args, environ, 0);
    execve("/usr/bin/true", args, environ);
#endif
#ifdef __linux__
    // As Blood replaces a file: a new one beside it gets the rights of the old one and then its name.
    struct stat st;
    int fresh = open("fresh.txt", O_WRONLY | O_CREAT, 0600);
    if (fchmod(fresh, 0640) || fstat(fresh, &st) || (st.st_mode & 07777) != 0640 || rename("fresh.txt", "mine.txt")) puts("can't replace its own file");
    if (fchmod(fresh, 0755) || fstat(fresh, &st) || (st.st_mode & 07777) != 0644) puts("can't replace a file from a stick, or made a program");
    if (!fchmod(fresh, 04600)) puts("made a program for everybody");
#endif
    // What it may do.
    if (writes("mine.txt") && reads("mine.txt")) puts("KEEPS ITS OWN");
    if (reads("../about.txt")) puts("READS ITSELF");
#ifdef __APPLE__
    if (!reads("/usr/share/zoneinfo/Asia/Tokyo")) puts("knows no time zones");
    DIR *var = opendir("/var/");
    if (var) puts("looked around in /var");
#endif
    char line[4096];
    size_t got = fread(line, 1, sizeof line - 1, stdin);
    line[got] = 0;
    printf("WAS TOLD %s", line);
    return 0;
}
