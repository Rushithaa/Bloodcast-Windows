// Which links the own list goes into.
#include <dlfcn.h>

// Whether `disk` can be read without a question. macOS asks about those that can be taken out and says here, without asking, whether the
// user allowed it already, or allowed everything.
static bool is_allowed_disk(const struct statfs *disk) {
    static int (*allowed)(CFStringRef service, CFDictionaryRef options);
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        void *lib = dlopen("/System/Library/PrivateFrameworks/TCC.framework/TCC", RTLD_LAZY);
        if (lib) allowed = (int (*)(CFStringRef, CFDictionaryRef))dlsym(lib, "TCCAccessPreflight");
    });
    struct statfs home;
    if (!(disk->f_flags & MNT_LOCAL)) return false;
    if (statfs(home_path(), &home) == 0 && !memcmp(&home.f_fsid, &disk->f_fsid, sizeof home.f_fsid)) return true;
    return allowed && (!allowed(CFSTR("kTCCServiceSystemPolicyAllFiles"), NULL) || !allowed(CFSTR("kTCCServiceSystemPolicyRemovableVolumes"), NULL));
}

// Only where a search on the whole Mac goes too.
static bool may_go_to(const char *real) {
    struct statfs disk;
    if (statfs(real, &disk) || !is_allowed_disk(&disk)) return false;
    char folder[PATH_MAX] = "/", so_far[PATH_MAX] = "", name[NAME_MAX + 1];
    for (const char *at = real + 1; *at; at += strcspn(at, "/"), at += *at == '/') {
        snprintf(name, sizeof name, "%.*s", (int)strcspn(at, "/"), at);
        snprintf(so_far, sizeof so_far, "%s%s", folder, name);
        if (name[0] == '.' || ends_with(name, ".app") || going_into(folder, name, !strcmp(so_far, disk.f_mntonname)) == STAYS_OUT || folder_is_file(folder, name)) return false;
        snprintf(folder, sizeof folder, "%s/", so_far);
    }
    return true;
}
#include "../links.inc"

typedef struct { uint32_t folder, before; } Ahead;
typedef struct { Ahead *all; size_t count, cap; } Aheads;

static void go_ahead(Aheads *a, Ahead one) {
    a->all = room_for(a->all, &a->cap, a->count + 1, sizeof *a->all);
    a->all[a->count++] = one;
}

// Takes `.`, `..` and slashes that are too many out of a whole path, without asking a disk.
static void tidy_path(char *path) {
    char *to = path;
    for (const char *at = path; *at;) {
        while (*at == '/') at++;
        size_t n = strcspn(at, "/");
        if (n == 2 && !memcmp(at, "..", 2)) while (to > path && *--to != '/') {}
        else if (n && !(n == 1 && *at == '.')) *to++ = '/', memmove(to, at, n), to += n;
        at += n;
    }
    if (to == path) *to++ = '/';
    *to = 0;
}

// Whether it is clear without asking a disk that the link at `path` is nothing to go into: it stays in `top`, or is on a disk elsewhere.
static bool leads_nowhere(char *path, const char *top, const struct statfs *disks, int count) {
    char text[PATH_MAX], whole[2 * PATH_MAX];
    ssize_t n = readlink(path, text, sizeof text - 1);
    if (n <= 0) return true;
    text[n] = 0;
    snprintf(whole, sizeof whole, "%.*s%s", *text == '/' ? 0 : (int)(strrchr(path, '/') + 1 - path), path, text);
    tidy_path(whole);
    const struct statfs *on = NULL;
    for (int i = 0; i < count; i++) if (is_within(whole, disks[i].f_mntonname) && (!on || strlen(disks[i].f_mntonname) > strlen(on->f_mntonname))) on = &disks[i];
    return is_within(whole, top) || (on && !(on->f_flags & MNT_LOCAL));
}

// Finds out which of `all` lead out of the list, into `links`, and which of `all` those are, into `asked`.
static Targets links_out(const List *l, const Aheads *all, Links *links, Aheads *asked) {
    struct statfs *disks = NULL;
    int count = all->count ? getmntinfo_r_np(&disks, MNT_NOWAIT) : 0;
    char path[PATH_MAX];
    for (size_t i = 0; i < all->count; i++) {
        size_t n = listed_path(l, all->all[i].folder, path, sizeof path);
        if (!n) continue;
        path[n - 1] = 0;
        if (!leads_nowhere(path, folder_name(l, 0), disks, count)) add_link(links, path), go_ahead(asked, all->all[i]);
    }
    free(disks);
    follow_links(links, folder_name(l, 0));
    return targets_of(links);
}

// Notes where the link `folder` leads. Returns whether there was room for it.
static bool name_link(List *l, uint32_t folder, const char *real) {
    if (l->name_len + 2 * PATH_MAX >= GONE_INTO) return false;
    char *name = strdup(folder_name(l, folder));
    if (!name) abort();
    const ListedFolder *in = &l->folders[l->folders[folder].parent];
    uint32_t at = in->file;
    for (uint32_t before = folder - in->child;; at++) if (l->files[at].name & GONE_INTO && !before--) break;
    pthread_rwlock_wrlock(&g_list_lock);
    uint32_t named = list_name(l, name, strlen(name));
    list_name(l, real, strlen(real));
    l->folders[folder].name = named | IS_LINK;
    l->files[at].name = named | IS_FOLDER | GONE_INTO;
    pthread_rwlock_unlock(&g_list_lock);
    free(name);
    return true;
}
