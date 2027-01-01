// Folders that are links, as when somebody moved Documents to another disk and left a link at home. A link is only gone into when it leads
// out of the folder that is looked through: what is in there is found anyway. Whoever includes this says with `may_go_to` which places
// outside are fine.
#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

// Nobody waits longer than this for a disk that does not answer.
#define LINKS_WAIT_NS 1000000000ll
#define LINKS_THREADS 4
// So many may hang on such disks before there is no asking for more.
#define LINKS_HANGING 16

static bool may_go_to(const char *real);

// `link` are the links, and `real` is where each leads, or NULL for one that is not gone into.
typedef struct { char **link, **real; size_t count; } Links;

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t done;
    Links links;
    char *top;
    size_t next, left, holders;
} LinksAsked;

static _Atomic int g_links_hanging;

static bool is_within(const char *path, const char *folder) {
    size_t n = strlen(folder);
    while (n && folder[n - 1] == '/') n--;
    return !strncmp(path, folder, n) && (!path[n] || path[n] == '/');
}

static void drop_links(Links *x) {
    for (size_t i = 0; i < x->count; i++) free(x->link[i]), free(x->real[i]);
    free(x->link), free(x->real);
    *x = (Links){};
}

static void add_link(Links *x, const char *link) {
    if (!(x->count & (x->count + 1))) {
        size_t cap = 2 * (x->count + 1);
        x->link = realloc(x->link, cap * sizeof *x->link), x->real = realloc(x->real, cap * sizeof *x->real);
        if (!x->link || !x->real) abort();
    }
    x->link[x->count] = strdup(link), x->real[x->count] = NULL;
    x->count++;
}

// Unlocks it, and frees it after the last who has it.
static void let_links_go(LinksAsked *a) {
    bool last = !--a->holders;
    pthread_mutex_unlock(&a->lock);
    if (!last) return;
    drop_links(&a->links);
    pthread_mutex_destroy(&a->lock), pthread_cond_destroy(&a->done);
    free(a->top), free(a);
}

static void *ask_links(void *arg) {
    LinksAsked *a = arg;
    pthread_mutex_lock(&a->lock);
    while (a->next < a->links.count) {
        size_t i = a->next++;
        pthread_mutex_unlock(&a->lock);
        char *real = realpath(a->links.link[i], NULL);
        struct stat st;
        if (real && (is_within(real, a->top) || is_within(a->top, real) || stat(real, &st) || !S_ISDIR(st.st_mode) || !may_go_to(real))) free(real), real = NULL;
        pthread_mutex_lock(&a->lock);
        a->links.real[i] = real;
        if (!--a->left) pthread_cond_signal(&a->done);
    }
    let_links_go(a);
    g_links_hanging--;
    return NULL;
}

// Finds out where the links lead, seen from the folder `top` that is looked through.
static void follow_links(Links *x, const char *top) {
    LinksAsked *a = x->count ? calloc(1, sizeof *a) : NULL;
    if (!a) return;
    pthread_mutex_init(&a->lock, NULL), pthread_cond_init(&a->done, NULL);
    for (size_t i = 0; i < x->count; i++) add_link(&a->links, x->link[i]);
    a->top = realpath(top, NULL) ?: strdup(top);
    a->left = x->count, a->holders = 1;
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += (until.tv_nsec + LINKS_WAIT_NS) / 1000000000, until.tv_nsec = (until.tv_nsec + LINKS_WAIT_NS) % 1000000000;
    pthread_mutex_lock(&a->lock);
    for (size_t i = 0; i < LINKS_THREADS && i < x->count && g_links_hanging < LINKS_HANGING; i++) {
        pthread_t thread;
        if (pthread_create(&thread, NULL, ask_links, a)) break;
        pthread_detach(thread);
        g_links_hanging++, a->holders++;
    }
    while (a->holders > 1 && a->left && pthread_cond_timedwait(&a->done, &a->lock, &until) == 0) {}
    for (size_t i = 0; i < x->count; i++) x->real[i] = a->links.real[i], a->links.real[i] = NULL;
    let_links_go(a);
}

static int by_target(const void *a, const void *b) {
    char **x = *(char ***)a, **y = *(char ***)b;
    return strcmp(*x, *y) ?: (x > y) - (x < y);
}

static int as_target(const void *path, const void *one) { return strcmp(path, **(char ***)one); }

// Where the links lead, in order, so that `is_target` finds it. Of links to the same folder only the first stays.
typedef struct { char ***all; size_t count; } Targets;

static Targets targets_of(Links *x) {
    Targets t = { calloc(x->count + 1, sizeof *t.all), 0 };
    if (!t.all) abort();
    for (size_t i = 0; i < x->count; i++) if (x->real[i]) t.all[t.count++] = &x->real[i];
    qsort(t.all, t.count, sizeof *t.all, by_target);
    size_t kept = 0;
    for (size_t i = 0; i < t.count; i++) {
        if (kept && !strcmp(*t.all[kept - 1], *t.all[i])) free(*t.all[i]), *t.all[i] = NULL;
        else t.all[kept++] = t.all[i];
    }
    t.count = kept;
    return t;
}

static bool is_target(const Targets *t, const char *path) { return t->count && bsearch(path, t->all, t->count, sizeof *t->all, as_target); }
