// What a picture says about itself, and copies of it that are smaller or of another kind, for extensions (native/altered.h). A process
// beside Bloodcast does it with the system's gdk-pixbuf and ends: a picture can be made to break what reads it.
#include "host.h"
#include "talk.h"
#include "../altered.h"
#include "../dots.h"
#include "exif.h"
#include <dlfcn.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>

#define MOST_DOTS 200000000.0

static void in_json(const char *text) {
    putchar('"');
    for (const unsigned char *c = (const unsigned char *)text; *c; c++) {
        if (*c < 32) printf("\\u%04x", *c);
        else { if (*c == '"' || *c == '\\') putchar('\\'); putchar(*c); }
    }
    putchar('"');
}

// What of gdk-pixbuf is used.
static struct {
    void *(*open)(const char *, void *), *(*info)(const char *, int *, int *), *(*turned)(void *), *(*scaled)(void *, int, int, int), *(*on_white)(void *, int, int, int, int, int, uint32_t, uint32_t);
    char *(*kind)(void *);
    int (*width)(void *), (*height)(void *), (*clear)(void *), (*save)(void *, char **, size_t *, const char *, char **, char **, void *);
} pix;

static bool load(void) {
    void *lib = dlopen("libgdk_pixbuf-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return false;
    pix.open = (typeof(pix.open))dlsym(lib, "gdk_pixbuf_new_from_file");
    pix.info = (typeof(pix.info))dlsym(lib, "gdk_pixbuf_get_file_info");
    pix.kind = (typeof(pix.kind))dlsym(lib, "gdk_pixbuf_format_get_name");
    pix.turned = (typeof(pix.turned))dlsym(lib, "gdk_pixbuf_apply_embedded_orientation");
    pix.scaled = (typeof(pix.scaled))dlsym(lib, "gdk_pixbuf_scale_simple");
    pix.on_white = (typeof(pix.on_white))dlsym(lib, "gdk_pixbuf_composite_color_simple");
    pix.width = (typeof(pix.width))dlsym(lib, "gdk_pixbuf_get_width");
    pix.height = (typeof(pix.height))dlsym(lib, "gdk_pixbuf_get_height");
    pix.clear = (typeof(pix.clear))dlsym(lib, "gdk_pixbuf_get_has_alpha");
    pix.save = (typeof(pix.save))dlsym(lib, "gdk_pixbuf_save_to_bufferv");
    return pix.open && pix.info && pix.kind && pix.turned && pix.scaled && pix.on_white && pix.width && pix.height && pix.clear && pix.save;
}

static int one_copy(const Altered *a, const char *path, const char *has) {
    const char *kind = *a->kind ? a->kind : !strcmp(has, "jpeg") || !strcmp(has, "tiff") ? has : "png";
    void *p = pix.open(path, NULL);
    if (!p || !(p = pix.turned(p))) return 1;
    double wide = pix.width(p), high = pix.height(p), scale = fmin(1, fmin(a->w ? a->w / wide : 1, a->h ? a->h / high : 1));
    int w = (int)fmax(1, lround(wide * scale)), h = (int)fmax(1, lround(high * scale));
    bool jpeg = !strcmp(kind, "jpeg");
    if (jpeg && pix.clear(p)) p = pix.on_white(p, w, h, 2, 255, 16, 0xFFFFFF, 0xFFFFFF);
    else if (scale < 1) p = pix.scaled(p, w, h, 2);
    if (!p) return 1;
    char quality[8], *bytes = NULL, *names[] = { "quality", NULL }, *values[] = { quality, NULL }, name[300];
    size_t len = 0;
    snprintf(quality, sizeof quality, "%d", a->quality);
    if (!pix.save(p, &bytes, &len, kind, jpeg ? names : NULL, jpeg ? values : NULL, NULL) || !altered_keep(a, kind, bytes, len, name)) return 1;
    char *file = a->beside ? bloodcast_format("%s/%s", a->folder, name) : name;
    printf("{\"file\":");
    in_json(file);
    printf(",\"format\":\"%s\",\"width\":%d,\"height\":%d,\"size\":%zu,\"was\":%lld}", kind, w, h, len, (long long)a->len);
    return fflush(stdout) ? 1 : 0;
}

bool bloodcast_altered(void) {
    if (!bloodcast_started_as("--altered")) return false;
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    alarm(60);
    setrlimit(RLIMIT_AS, &(struct rlimit){ 2ul << 30, 2ul << 30 });
    static char asked[40000];
    size_t len = fread(asked, 1, sizeof asked - 1, stdin);
    const char *part[ALTERED_PARTS];
    char *rest = asked;
    int count = 0;
    while (count < ALTERED_PARTS && rest && rest <= asked + len) part[count++] = strsep(&rest, "\n");
    Altered a;
    if (count != ALTERED_PARTS || !altered_open(&a, part) || !load()) _exit(1);
    char path[40];
    snprintf(path, sizeof path, "/proc/self/fd/%d", a.fd);
    int wide = 0, high = 0;
    void *format = pix.info(path, &wide, &high);
    const char *kind = format ? pix.kind(format) : NULL;
    if (!kind || wide < 1 || high < 1 || (double)wide * high > MOST_DOTS) _exit(1);
    // Each color has 8 bits here, whatever the file has.
    if (*a.folder && !dots_fit(wide, high, 8)) _exit(1);
    if (*a.folder) _exit(one_copy(&a, path, kind));
    uint8_t *bytes = malloc((size_t)a.len + 1);
    ssize_t got = bytes ? pread(a.fd, bytes, (size_t)a.len, 0) : -1;
    printf("{\"width\":%d,\"height\":%d,\"size\":%lld,\"format\":\"%s\"", wide, high, (long long)a.len, kind);
    if (got > 0) exif_write(bytes, (size_t)got, stdout);
    printf("}");
    _exit(fflush(stdout) ? 1 : 0);
}

#define PNG_NS 15000000000ull
#define MOST_PNG (64u << 20)

extern char **environ;

// Writes the picture that is its input as a PNG.
bool bloodcast_png_written(void) {
    if (!bloodcast_started_as("--as-png")) return false;
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    setrlimit(RLIMIT_AS, &(struct rlimit){ 2ul << 30, 2ul << 30 });
    const char *path = "/proc/self/fd/0";
    int wide = 0, high = 0;
    if (!load() || !pix.info(path, &wide, &high) || !dots_fit(wide, high, 8)) _exit(1);
    void *p = pix.open(path, NULL);
    char *bytes = NULL;
    size_t len = 0;
    if (!p || !(p = pix.turned(p)) || !pix.save(p, &bytes, &len, "png", (char *[]){ "compression", NULL }, (char *[]){ "1", NULL }, NULL)) _exit(1);
    _exit(fwrite(bytes, 1, len, stdout) == len && !fflush(stdout) ? 0 : 1);
}

// The picture in `file` as a PNG, or NULL when it can't be read or takes too long. It waits for that, so it is called beside the loop. The caller frees it.
uint8_t *bloodcast_as_png(int file, size_t *len) {
    int ends[2];
    if (pipe2(ends, O_CLOEXEC)) return NULL;
    posix_spawn_file_actions_t does;
    posix_spawn_file_actions_init(&does);
    posix_spawn_file_actions_adddup2(&does, file, 0);
    posix_spawn_file_actions_adddup2(&does, ends[1], 1);
    pid_t child;
    int status = -1;
    bool began = !posix_spawn(&child, "/proc/self/exe", &does, NULL, (char *[]){ "bloodcast", "--as-png", NULL }, environ);
    posix_spawn_file_actions_destroy(&does);
    close(ends[1]);
    Text got = {};
    char some[65536];
    ssize_t n = -1;
    uint64_t end = bloodcast_now_ns() + PNG_NS;
    for (uint64_t now; began && got.len <= MOST_PNG && (now = bloodcast_now_ns()) < end;) {
        if (poll(&(struct pollfd){ ends[0], POLLIN, 0 }, 1, (int)((end - now) / 1000000) + 1) <= 0) continue;
        if ((n = read(ends[0], some, sizeof some)) <= 0) break;
        bloodcast_add_bytes(&got, some, (size_t)n);
    }
    close(ends[0]);
    if (began && n) kill(child, SIGKILL);
    if (began && waitpid(child, &status, 0) == child && !status && got.len) return *len = got.len, (uint8_t *)got.data;
    free(got.data);
    return NULL;
}
