// An own list of the names of files, for those who would rather not have Spotlight asked. It is made by going through the folders when
// files are looked for. Between that it lies in a file, and the next time only folders that changed are read again. Nothing watches or
// runs meanwhile.
#include "../names.inc"
#include <sys/attr.h>
#include <sys/mount.h>
#include <sys/resource.h>
#include <sys/vnode.h>
#include <sys/xattr.h>
#include <time.h>

#define IS_FOLDER 0x80000000u
#define GONE_INTO 0x40000000u
#define NAME_AT(e) ((e).name & ~(IS_FOLDER | GONE_INTO))
#define NO_FOLDER UINT32_MAX
// In the name of a listed folder: it is a link. Behind its name stands where that leads, or nothing when it is not gone into. Among the
// files a link is GONE_INTO, and IS_FOLDER only when it is.
#define IS_LINK 0x80000000u
#define LIST_FORM 0x424C4634u
// Longer than this a list is not taken for what is there.
#define LIST_FRESH 10
#define LIST_REST 40
// Room for a folded name.
#define LIST_FOLDED 1024
#ifndef LIST_ENDING
#define LIST_ENDING @".list"
#endif

// `letters` is what `letter_set` tells of its name.
typedef struct { uint32_t name, folder, letters; int32_t changed; } ListedFile;
// Its files and the folders in it are each in one piece.
typedef struct { uint32_t name, parent, file, files, child, children; int64_t changed; } ListedFolder;
typedef struct {
    char *names;
    ListedFile *files;
    ListedFolder *folders;
    size_t name_len, name_cap, file_count, file_cap, folder_count, folder_cap;
} List;

// The folders at the top: a test has others.
static const char *g_list_top = "/";

// Held to add to a list, and to look in one meanwhile.
static pthread_rwlock_t g_list_lock = PTHREAD_RWLOCK_INITIALIZER;
// How many folders were read, and not taken over.
static _Atomic uint64_t g_list_read;

static void *room_for(void *all, size_t *cap, size_t need, size_t size) {
    if (need <= *cap) return all;
    *cap = MAX(need, *cap * 2);
    all = realloc(all, *cap * size);
    if (!all) abort();
    return all;
}

static uint32_t list_name(List *l, const char *name, size_t len) {
    l->names = room_for(l->names, &l->name_cap, l->name_len + len + 1, 1);
    memcpy(l->names + l->name_len, name, len);
    l->names[l->name_len + len] = 0;
    l->name_len += len + 1;
    return (uint32_t)(l->name_len - len - 1);
}

static void list_file(List *l, ListedFile e) {
    l->files = room_for(l->files, &l->file_cap, l->file_count + 1, sizeof *l->files);
    l->files[l->file_count++] = e;
}

// Which letters are in a folded text, a bit for each. Digits share five, and whatever is not in ASCII has the last one.
static uint32_t letter_set(const char *folded) {
    uint32_t all = 0;
    for (const uint8_t *c = (const uint8_t *)folded; *c; c++) all |= *c >= 0x80 ? 1u << 31 : *c >= 'a' && *c <= 'z' ? 1u << (*c - 'a') : *c >= '0' && *c <= '9' ? 1u << (26 + (*c - '0') / 2) : 0;
    return all;
}

static uint32_t letter_set_of(const char *name) {
    char folded[LIST_FOLDED];
    fold(name, folded, sizeof folded);
    return letter_set(folded);
}

static void list_folder(List *l, ListedFolder f) {
    l->folders = room_for(l->folders, &l->folder_cap, l->folder_count + 1, sizeof *l->folders);
    l->folders[l->folder_count++] = f;
}

static void drop_list(List *l) {
    free(l->names), free(l->files), free(l->folders);
    *l = (List){};
}

static const char *folder_name(const List *l, uint32_t folder) { return l->names + (l->folders[folder].name & ~IS_LINK); }

// Where the link `folder` leads, or NULL when it is none or not gone into.
static const char *led_to(const List *l, uint32_t folder) {
    if (!(l->folders[folder].name & IS_LINK)) return NULL;
    const char *name = folder_name(l, folder), *real = name + strlen(name) + 1;
    return *real ? real : NULL;
}

// Its path with a slash at the end, or 0 when that is too long. With `real` it is the one without links.
static size_t path_in_list(const List *l, uint32_t folder, bool real, char *out, size_t cap) {
    uint32_t way[256];
    int depth = 0;
    const char *from = NULL;
    for (uint32_t at = folder; at != NO_FOLDER && !from; at = l->folders[at].parent) {
        if (depth == 256) return 0;
        way[depth++] = at;
        if (real) from = led_to(l, at);
    }
    size_t n = 0;
    while (depth) {
        const char *name = folder_name(l, way[--depth]);
        if (from) name = from, from = NULL;
        size_t len = strlen(name);
        if (n + len + 2 > cap) return 0;
        memcpy(out + n, name, len);
        n += len;
        if (!n || out[n - 1] != '/') out[n++] = '/';
    }
    out[n] = 0;
    return n;
}

static size_t listed_path(const List *l, uint32_t folder, char *out, size_t cap) { return path_in_list(l, folder, false, out, cap); }

static bool ends_with(const char *text, const char *end) {
    size_t n = strlen(text), m = strlen(end);
    return n >= m && !strcasecmp(text + n - m, end);
}

static bool is_one_of(const char *name, const char *const *names) {
    for (; *names; names++) if (!strcmp(name, *names)) return true;
    return false;
}

static const char *home_path(void) {
    static char *home;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ home = strdup(NSHomeDirectory().fileSystemRepresentation); });
    return home;
}

// The part of `folder` behind the home folder of whoever it belongs to, or NULL.
static const char *in_a_home(const char *folder) {
    size_t n = strlen(home_path());
    if (!strncmp(folder, home_path(), n) && folder[n] == '/') return folder + n + 1;
    if (strncmp(folder, "/Users/", 7)) return NULL;
    const char *rest = strchr(folder + 7, '/');
    return rest ? rest + 1 : NULL;
}

typedef enum { STAYS_OUT, GOES_IN, GOES_IN_LATER } Going;

// Whether to go into the folder `name` of `folder`, which ends with a slash. Those that macOS may ask about come last, since reading one
// waits for the answer.
static Going going_into(const char *folder, const char *name, bool mounted) {
    static const char *const system[] = { "System", "Library", "Volumes", "private", "dev", "cores", "usr", "bin", "sbin", "Network", "nix", NULL };
    static const char *const asked[] = { "Desktop", "Documents", "Downloads", NULL }, *const clouds[] = { "Mobile Documents", "CloudStorage", NULL };
    if (!strcmp(folder, g_list_top)) return !strcmp(name, "Volumes") ? GOES_IN_LATER : is_one_of(name, system) ? STAYS_OUT : GOES_IN;
    if (mounted) {
        // Another disk is only gone into where macOS shows them, and one on a server is not.
        char path[PATH_MAX];
        struct statfs disk;
        snprintf(path, sizeof path, "%s%s", folder, name);
        return !strcmp(folder, "/Volumes/") && statfs(path, &disk) == 0 && disk.f_flags & MNT_LOCAL ? GOES_IN : STAYS_OUT;
    }
    if (!strcmp(name, "node_modules")) return STAYS_OUT;
    const char *home = in_a_home(folder);
    if (home && !*home) return is_one_of(name, asked) ? GOES_IN_LATER : GOES_IN;
    if (home && !strcmp(home, "Library/")) return is_one_of(name, clouds) ? GOES_IN_LATER : STAYS_OUT;
    // Music and TV keep their libraries there, and macOS asks about those too.
    if (home && ((!strcmp(home, "Music/") && !strcmp(name, "Music")) || (!strcmp(home, "Movies/") && !strcmp(name, "TV")))) return STAYS_OUT;
    return GOES_IN;
}

#include "own_links.inc"

// macOS keeps many names with the marks apart from their letters, which nobody types.
static uint32_t list_typed_name(List *l, const char *name) {
    size_t len = strlen(name);
    bool plain = true;
    for (size_t i = 0; i < len && plain; i++) plain = (uint8_t)name[i] < 0x80;
    if (plain) return list_name(l, name, len);
    @autoreleasepool {
        const char *typed = @(name).precomposedStringWithCanonicalMapping.UTF8String;
        return list_name(l, typed ?: name, strlen(typed ?: name));
    }
}

// What one thread read: the folders in it have in `child` where they were in the list before, or NO_FOLDER, and in `parent` whether they come later.
// `links`: whether links may be gone into.
typedef struct { List l; ListedFolder *read; bool links; } Part;

static uint32_t listed_before(const List *was, uint32_t folder, const char *name, uint32_t *next) {
    if (folder == NO_FOLDER) return NO_FOLDER;
    const ListedFolder *f = &was->folders[folder];
    for (uint32_t i = 0; i < f->children; i++) {
        uint32_t at = f->child + (*next + i) % f->children;
        if (!strcmp(folder_name(was, at), name)) {
            *next = at - f->child + 1;
            return at;
        }
    }
    return NO_FOLDER;
}

static int64_t nanoseconds(struct timespec t) { return t.tv_sec * 1000000000ll + t.tv_nsec; }

// Takes a folder over from the list before.
static void take_over(Part *p, const List *was, const ListedFolder *f) {
    uint32_t child = f->child;
    for (uint32_t i = 0; i < f->files; i++) {
        ListedFile e = was->files[f->file + i];
        const char *name = was->names + NAME_AT(e);
        uint32_t at = list_name(&p->l, name, strlen(name));
        uint32_t link = e.name & GONE_INTO ? was->folders[child].name & IS_LINK : 0;
        // Where it leads is asked again each time.
        if (link) list_name(&p->l, "", 0);
        list_file(&p->l, (ListedFile){ .name = at | (e.name & (link ? GONE_INTO : IS_FOLDER | GONE_INTO)), .letters = e.letters, .changed = e.changed });
        if (e.name & GONE_INTO) list_folder(&p->l, (ListedFolder){ .name = at | link, .child = child++ });
    }
}

// Reads the folder at `path`, or takes it over when nothing came, went or was renamed there.
static void read_listed(Part *p, const List *was, uint32_t before, char *path, bool later, ListedFolder *out) {
    size_t first = p->l.file_count, child = p->l.folder_count;
    struct stat st;
    if (before != NO_FOLDER && was->folders[before].changed && lstat(path, &st) == 0 && nanoseconds(st.st_ctimespec) == was->folders[before].changed) {
        take_over(p, was, &was->folders[before]);
        out->changed = was->folders[before].changed;
    } else {
        int fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd < 0) return;
        atomic_fetch_add(&g_list_read, 1);
        if (fstat(fd, &st) == 0) out->changed = nanoseconds(st.st_ctimespec);
        struct attrlist want = { .bitmapcount = ATTR_BIT_MAP_COUNT, .commonattr = ATTR_CMN_RETURNED_ATTRS | ATTR_CMN_NAME | ATTR_CMN_OBJTYPE | ATTR_CMN_MODTIME, .dirattr = ATTR_DIR_MOUNTSTATUS };
        _Alignas(8) char all[32768];
        uint32_t next = 0;
        for (int n; (n = getattrlistbulk(fd, &want, all, sizeof all, 0)) != 0;) {
            // Half a folder is read again next time.
            if (n < 0) { out->changed = 0; break; }
            char *entry = all;
            for (int i = 0; i < n; i++, entry += *(uint32_t *)entry) {
                char *at = entry + sizeof(uint32_t), *name = NULL;
                attribute_set_t has;
                memcpy(&has, at, sizeof has), at += sizeof has;
                if (has.commonattr & ATTR_CMN_NAME) {
                    attrreference_t where;
                    memcpy(&where, at, sizeof where);
                    name = at + where.attr_dataoffset;
                    at += sizeof where;
                }
                fsobj_type_t type = VNON;
                struct timespec changed = {};
                uint32_t mounted = 0;
                if (has.commonattr & ATTR_CMN_OBJTYPE) memcpy(&type, at, sizeof type), at += sizeof type;
                if (has.commonattr & ATTR_CMN_MODTIME) memcpy(&changed, at, sizeof changed), at += sizeof changed;
                if (has.dirattr & ATTR_DIR_MOUNTSTATUS) memcpy(&mounted, at, sizeof mounted);
                if (!name || name[0] == '.' || !is_name(name) || ends_with(name, ".app")) continue;
                int32_t when = (int32_t)MIN(MAX(changed.tv_sec, 0), INT32_MAX);
                uint32_t mark = 0;
                Going goes = STAYS_OUT;
                if (type == VDIR && !folder_is_file(path, name)) {
                    mark = IS_FOLDER;
                    goes = going_into(path, name, mounted & (DIR_MNTSTATUS_MNTPOINT | DIR_MNTSTATUS_TRIGGER));
                }
                uint32_t link = type == VLNK && p->links ? IS_LINK : 0;
                if (link) goes = going_into(path, name, false);
                if (goes != STAYS_OUT) mark |= GONE_INTO;
                uint32_t named = list_typed_name(&p->l, name);
                if (link && goes != STAYS_OUT) list_name(&p->l, "", 0);
                list_file(&p->l, (ListedFile){ .name = named | mark, .letters = letter_set_of(p->l.names + named), .changed = when });
                if (goes != STAYS_OUT) list_folder(&p->l, (ListedFolder){ .name = named | link, .child = listed_before(was, before, p->l.names + named, &next) });
            }
        }
        close(fd);
    }
    for (size_t i = child; i < p->l.folder_count; i++) p->l.folders[i].parent = later && going_into(path, folder_name(&p->l, (uint32_t)i), false) == GOES_IN_LATER;
    out->files = (uint32_t)(p->l.file_count - first);
    out->children = (uint32_t)(p->l.folder_count - child);
}

// What is still to be read: `next` all at once, `later` one after another, and `links` when it is known where they lead. That is `led`.
typedef struct { Aheads next, later, links; bool puts_off; const Targets *led; } ToRead;

// Whether a folder in a link is one that another link leads to, and is listed there.
static bool is_led_to(const List *l, uint32_t folder, const Targets *led) {
    char path[PATH_MAX];
    size_t n = path_in_list(l, folder, true, path, sizeof path);
    if (n) path[n - 1] = 0;
    return n && is_target(led, path);
}

// Reads the folders in `next`, and puts those in them in its place, or where else they belong.
static void read_ahead(List *l, const List *was, ToRead *t) {
    Aheads ahead = t->next;
    size_t each = MAX(16, ahead.count / 64 + 1), parts = (ahead.count + each - 1) / each;
    bool later = t->puts_off, links = strcmp(folder_name(l, 0), "/") != 0;
    Part *part = calloc(parts, sizeof *part);
    if (!part) abort();
    dispatch_apply(parts, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^(size_t k) {
        // What is only in iCloud stays there.
        int was_fetched = getiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_THREAD);
        setiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_THREAD, IOPOL_MATERIALIZE_DATALESS_FILES_OFF);
        size_t from = k * each, to = MIN(from + each, ahead.count);
        part[k].links = links;
        part[k].read = calloc(to - from, sizeof *part[k].read);
        if (!part[k].read) abort();
        char path[PATH_MAX];
        for (size_t i = from; i < to; i++) if (listed_path(l, ahead.all[i].folder, path, sizeof path)) read_listed(&part[k], was, ahead.all[i].before, path, later, &part[k].read[i - from]);
        setiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_THREAD, was_fetched);
    });
    t->next = (Aheads){};
    pthread_rwlock_wrlock(&g_list_lock);
    for (size_t k = 0; k < parts; k++) {
        List *p = &part[k].l;
        size_t names = l->name_len, first = l->file_count, file = first, child = 0, from = k * each, to = MIN(from + each, ahead.count);
        // The marks need two bits of where a name is.
        if (names + p->name_len < GONE_INTO) {
            l->names = room_for(l->names, &l->name_cap, names + p->name_len, 1);
            if (p->name_len) memcpy(l->names + names, p->names, p->name_len);
            l->name_len += p->name_len;
            for (size_t i = from; i < to; i++) {
                ListedFolder read = part[k].read[i - from], *f = &l->folders[ahead.all[i].folder];
                for (size_t e = file - first; e < file - first + read.files; e++) list_file(l, (ListedFile){ p->files[e].name + (uint32_t)names, ahead.all[i].folder, p->files[e].letters, p->files[e].changed });
                f->file = (uint32_t)file, f->files = read.files, f->changed = read.changed;
                f->child = (uint32_t)l->folder_count, f->children = read.children;
                file += read.files;
                for (uint32_t c = 0; c < read.children; c++, child++) {
                    ListedFolder in = p->folders[child];
                    uint32_t at = (uint32_t)l->folder_count;
                    list_folder(l, (ListedFolder){ .name = in.name + (uint32_t)names, .parent = ahead.all[i].folder });
                    if (in.name & IS_LINK) go_ahead(&t->links, (Ahead){ at, in.child });
                    else if (!t->led || !is_led_to(l, at, t->led)) go_ahead(in.parent ? &t->later : &t->next, (Ahead){ at, in.child });
                }
            }
        }
        drop_list(p);
        free(part[k].read);
    }
    pthread_rwlock_unlock(&g_list_lock);
    free(part), free(ahead.all);
}

// Lists the home folder or the whole Mac into `l`. `was` is the list before, which spares most of the reading. `so_far` is called now and then.
static void list_files(List *l, bool mac, const List *was, void (^so_far)(void)) {
    const char *top = mac ? g_list_top : home_path();
    pthread_rwlock_wrlock(&g_list_lock);
    list_folder(l, (ListedFolder){ .name = list_name(l, top, strlen(top)), .parent = NO_FOLDER });
    pthread_rwlock_unlock(&g_list_lock);
    ToRead t = { .puts_off = true };
    go_ahead(&t.next, (Ahead){ 0, was->folder_count ? 0 : NO_FOLDER });
    while (t.next.count) {
        read_ahead(l, was, &t);
        so_far();
    }
    t.puts_off = false;
    for (size_t i = 0; i < t.later.count; i++) {
        go_ahead(&t.next, t.later.all[i]);
        while (t.next.count) read_ahead(l, was, &t);
        so_far();
    }
    Links links = {};
    Aheads asked = {};
    Targets led = links_out(l, &t.links, &links, &asked);
    // A link that is in the folder of another one is not followed, so this comes to an end.
    for (size_t i = 0; i < links.count; i++) if (links.real[i] && name_link(l, asked.all[i].folder, links.real[i])) go_ahead(&t.next, asked.all[i]);
    t.led = &led;
    while (t.next.count) {
        read_ahead(l, was, &t);
        so_far();
    }
    drop_links(&links);
    free(led.all), free(asked.all), free(t.next.all), free(t.later.all), free(t.links.all);
}

#pragma mark The list between two searches

static NSString *list_path(bool mac) { return [cache_path().stringByDeletingLastPathComponent stringByAppendingPathComponent:[mac ? @"files-mac" : @"files-home" stringByAppendingString:LIST_ENDING]]; }

typedef struct { uint32_t form, home; uint64_t names, files, folders; } ListHead;

// A list of another home folder is none.
static uint32_t home_mark(void) {
    uint32_t mark = LIST_FORM;
    for (const char *c = home_path(); *c; c++) mark = mark * 31 + (uint8_t)*c;
    return mark;
}

static void save_list(const List *l, bool mac) {
    NSString *path = list_path(mac), *new = [path stringByAppendingString:@".new"];
    [NSFileManager.defaultManager createDirectoryAtPath:path.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:@{NSFilePosixPermissions: @0700} error:nil];
    unlink(new.fileSystemRepresentation);
    int fd = open(new.fileSystemRepresentation, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return;
    FILE *f = fdopen(fd, "w");
    if (!f) { close(fd); unlink(new.fileSystemRepresentation); return; }
    ListHead head = { LIST_FORM, home_mark(), l->name_len, l->file_count, l->folder_count };
    bool whole = fwrite(&head, sizeof head, 1, f) == 1 && fwrite(l->names, 1, l->name_len, f) == l->name_len && fwrite(l->files, sizeof *l->files, l->file_count, f) == l->file_count && fwrite(l->folders, sizeof *l->folders, l->folder_count, f) == l->folder_count;
    if (fclose(f) != 0) whole = false;
    if (!whole || rename(new.fileSystemRepresentation, path.fileSystemRepresentation) != 0) unlink(new.fileSystemRepresentation);
}

// Whether nothing in it points out of it, for a file can be broken.
static bool is_sound(const List *l) {
    if (!l->name_len || !l->folder_count || l->names[l->name_len - 1]) return false;
    for (size_t i = 0; i < l->file_count; i++) if (NAME_AT(l->files[i]) >= l->name_len || l->files[i].folder >= l->folder_count) return false;
    for (size_t i = 0; i < l->folder_count; i++) {
        const ListedFolder *f = &l->folders[i];
        if ((f->name & ~IS_LINK) >= l->name_len || (f->name & IS_LINK && folder_name(l, (uint32_t)i) + strlen(folder_name(l, (uint32_t)i)) + 1 == l->names + l->name_len) || (i ? f->parent >= i : f->parent != NO_FOLDER) || (uint64_t)f->file + f->files > l->file_count || (uint64_t)f->child + f->children > l->folder_count) return false;
        uint32_t into = 0;
        for (uint32_t k = 0; k < f->files; k++) into += (l->files[f->file + k].name & GONE_INTO) != 0;
        if (into != f->children) return false;
    }
    return true;
}

static List saved_list(bool mac) {
    List l = {};
    FILE *f = fopen(list_path(mac).fileSystemRepresentation, "r");
    ListHead head;
    struct stat st;
    if (!f) return l;
    if (fread(&head, sizeof head, 1, f) == 1 && head.form == LIST_FORM && head.home == home_mark() && fstat(fileno(f), &st) == 0
        && head.names < GONE_INTO && head.files < UINT32_MAX && head.folders < UINT32_MAX && (uint64_t)st.st_size == sizeof head + head.names + head.files * sizeof *l.files + head.folders * sizeof *l.folders) {
        l.names = room_for(NULL, &l.name_cap, l.name_len = head.names, 1);
        l.files = room_for(NULL, &l.file_cap, l.file_count = head.files, sizeof *l.files);
        l.folders = room_for(NULL, &l.folder_cap, l.folder_count = head.folders, sizeof *l.folders);
        if (fread(l.names, 1, l.name_len, f) != l.name_len || fread(l.files, sizeof *l.files, l.file_count, f) != l.file_count || fread(l.folders, sizeof *l.folders, l.folder_count, f) != l.folder_count || !is_sound(&l)) drop_list(&l);
    }
    fclose(f);
    return l;
}

#pragma mark Looking in the list

// As many of the best get a closer look: whether they are there, and when they were opened.
#define LIST_CLOSER 250

typedef struct { uint32_t file; double rank; } Fitting;
typedef struct { Fitting fits; CFAbsoluteTime when; off_t size; bool there; } Closer;
typedef struct { Fitting *all; size_t count, cap; } Fittings;

static bool fits_better(Fitting a, Fitting b) { return a.rank != b.rank ? a.rank > b.rank : a.file < b.file; }

// The best is on top, and each is better than the two below it.
static void sink(Fittings *f, size_t at) {
    for (size_t best = at;; at = best) {
        for (size_t below = 2 * at + 1; below <= 2 * at + 2 && below < f->count; below++) if (fits_better(f->all[below], f->all[best])) best = below;
        if (best == at) return;
        Fitting one = f->all[at];
        f->all[at] = f->all[best], f->all[best] = one;
    }
}

static Fitting take_best(Fittings *f) {
    Fitting best = f->all[0];
    f->all[0] = f->all[--f->count];
    sink(f, 0);
    return best;
}

static NSArray<NSString *> *tree_of(NSString *ending) {
    static NSMutableDictionary<NSString *, NSArray<NSString *> *> *known;
    @synchronized (NSFileManager.defaultManager) {
        if (!known) known = [NSMutableDictionary dictionary];
        NSArray<NSString *> *tree = known[ending];
        if (tree) return tree;
        UTType *type = ending.length ? [UTType typesWithTag:ending tagClass:UTTagClassFilenameExtension conformingToType:nil].firstObject : nil;
        NSMutableArray<NSString *> *all = [NSMutableArray array];
        if (type) [all addObject:type.identifier];
        for (UTType *t in type.supertypes) [all addObject:t.identifier];
        return known[ending] = all;
    }
}

static char kind_listed(NSString *name, bool folder, long long size) { return folder ? 'd' : kind_of(tree_of(name.pathExtension.lowercaseString), name, size); }

// When the user last opened a file, as macOS notes it on the file itself.
static CFAbsoluteTime opened_at(const char *path) {
    struct { int64_t seconds, nanoseconds; } when;
    return getxattr(path, "com.apple.lastuseddate#PS", &when, sizeof when, 0, 0) == sizeof when ? (double)when.seconds - kCFAbsoluteTimeIntervalSince1970 : -HUGE_VAL;
}

static double worth_of(double fit, bool typed, CFAbsoluteTime when, CFAbsoluteTime now) {
    double days = MIN(MAX(0, (now - when) / 86400), 100000);
    return typed ? fit + 1.2 / (1 + days / 14) : -days;
}

static bool is_in(NSString *path, NSArray<NSString *> *folders) {
    if (!folders) return true;
    for (NSString *f in folders) if ([path hasPrefix:[f stringByAppendingString:@"/"]]) return true;
    return false;
}

// Which folders nothing is shown from, or NULL when there are none. A folder comes after the one it is in.
static bool *unwanted_folders(const List *l, NSArray<NSString *> *places, NSArray<NSString *> *scope) {
    if (places.count < 2 && !scope) return NULL;
    bool *out = calloc(l->folder_count, sizeof *out), *linked = calloc(l->folder_count, sizeof *linked);
    if (!out || !linked) abort();
    char path[PATH_MAX];
    for (size_t i = 0; i < l->folder_count; i++) {
        @autoreleasepool {
            uint32_t in = l->folders[i].parent;
            NSString *text = in != NO_FOLDER && out[in] == true && !scope ? nil : listed_path(l, (uint32_t)i, path, sizeof path) ? @(path) : nil;
            out[i] = !text || is_left_out([text substringToIndex:MAX(text.length, 1) - 1], places) || !is_in(text, scope);
            linked[i] = led_to(l, (uint32_t)i) || (in != NO_FOLDER && linked[in]);
            // A folder can be left out by either of its paths.
            if (linked[i] && !out[i]) out[i] = !path_in_list(l, (uint32_t)i, true, path, sizeof path) || is_left_out([@(path) substringToIndex:@(path).length - 1], places);
        }
    }
    free(linked);
    return out;
}

static Fittings fitting_in(const List *l, NSString *query, char kind, const bool *unwanted) {
    Words words, rest;
    split_words(&words, query.precomposedStringWithCanonicalMapping.UTF8String ?: "");
    bool folder = asks_folder(&rest, query.precomposedStringWithCanonicalMapping.UTF8String ?: "");
    CFAbsoluteTime now = CFAbsoluteTimeGetCurrent();
    size_t each = 8192, parts = (l->file_count + each - 1) / each;
    Fittings *part = calloc(MAX(parts, 1), sizeof *part), all = {};
    if (!part) abort();
    const Words *w = &words, *r = &rest;
    uint32_t wanted = letter_set(words.all), rest_wanted = folder ? letter_set(rest.all) : 0;
    dispatch_apply(parts, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^(size_t k) {
        @autoreleasepool {
            char name[LIST_FOLDED];
            for (size_t i = k * each; i < MIN((k + 1) * each, l->file_count); i++) {
                ListedFile e = l->files[i];
                if (unwanted && unwanted[e.folder]) continue;
                bool is_folder = e.name & IS_FOLDER;
                if (wanted & ~e.letters && !(folder && is_folder && !(rest_wanted & ~e.letters))) continue;
                double fit = 0;
                if (w->count) {
                    fold(l->names + NAME_AT(e), name, sizeof name);
                    fit = fit_name(name, w);
                    if (fit < 0 && folder && is_folder) fit = fit_name(name, r);
                    if (fit < 0) continue;
                } else if (kind != 'd' && is_folder) continue;
                CFAbsoluteTime when = e.changed - kCFAbsoluteTimeIntervalSince1970;
                if (!w->count && now - when > 60 * 86400.0) continue;
                // How large it is comes with the closer look.
                if (kind && kind_listed(@(l->names + NAME_AT(e)), is_folder, kind == 'v' ? LLONG_MAX : 0) != kind) continue;
                part[k].all = room_for(part[k].all, &part[k].cap, part[k].count + 1, sizeof *part[k].all);
                part[k].all[part[k].count++] = (Fitting){ (uint32_t)i, worth_of(fit, w->count, when, now) };
            }
        }
    });
    for (size_t k = 0; k < parts; k++) {
        all.all = room_for(all.all, &all.cap, all.count + part[k].count, sizeof *all.all);
        if (part[k].count) memcpy(all.all + all.count, part[k].all, part[k].count * sizeof *all.all);
        all.count += part[k].count;
        free(part[k].all);
    }
    free(part);
    for (size_t i = all.count / 2; i-- > 0;) sink(&all, i);
    return all;
}

// Its path, also as text. `path` has room for `PATH_MAX`.
static NSString *path_of(const List *l, uint32_t file, char *path) {
    ListedFile e = l->files[file];
    return listed_path(l, e.folder, path, PATH_MAX) && strlcat(path, l->names + NAME_AT(e), PATH_MAX) < PATH_MAX ? @(path) : nil;
}

static int closer_first(const void *a, const void *b) { return fits_better(((const Closer *)a)->fits, ((const Closer *)b)->fits) ? -1 : 1; }

// Looks at the file of `c` on the disk.
static void look_closer(const List *l, Closer *c, char kind, NSArray<NSString *> *places, bool typed, CFAbsoluteTime now) {
    char path[PATH_MAX];
    struct stat st;
    ListedFile e = l->files[c->fits.file];
    NSString *text = path_of(l, c->fits.file, path);
    if (!text || is_clutter(text) || is_left_out(text, places) || lstat(path, &st) || (kind && kind_listed(text, e.name & IS_FOLDER, st.st_size) != kind)) return;
    c->when = MAX(opened_at(path), (double)st.st_mtimespec.tv_sec - kCFAbsoluteTimeIntervalSince1970);
    c->fits.rank += worth_of(0, typed, c->when, now) - worth_of(0, typed, e.changed - kCFAbsoluteTimeIntervalSince1970, now);
    c->size = st.st_size;
    c->there = true;
}

static NSArray<NSString *> *find_listed(const List *l, NSString *query, char kind, NSString *place, NSUInteger most) {
    NSArray<NSString *> *places = [place componentsSeparatedByString:@"\x1F"], *scope = scope_for(places[0]);
    bool *unwanted = unwanted_folders(l, places, scope), typed = words_in(query).count;
    Fittings all = fitting_in(l, query, kind, unwanted);
    CFAbsoluteTime now = CFAbsoluteTimeGetCurrent();
    Closer *close = calloc(LIST_CLOSER, sizeof *close);
    if (!close) abort();
    size_t count = 0;
    while (all.count && count < LIST_CLOSER) {
        size_t from = count, end = count, each = 16;
        while (all.count && end < LIST_CLOSER) close[end++] = (Closer){ .fits = take_best(&all) };
        dispatch_apply((end - from + each - 1) / each, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^(size_t k) {
            @autoreleasepool {
                for (size_t i = from + k * each; i < MIN(from + (k + 1) * each, end); i++) look_closer(l, &close[i], kind, places, typed, now);
            }
        });
        for (size_t i = from; i < end; i++) if (close[i].there) close[count++] = close[i];
    }
    qsort(close, count, sizeof *close, closer_first);
    NSMutableArray<NSString *> *out = [NSMutableArray array];
    char path[PATH_MAX];
    for (size_t i = 0; i < MIN(count, most); i++) {
        NSString *text = path_of(l, close[i].fits.file, path);
        [out addObject:line_for(text, kind_listed(text, l->files[close[i].fits.file].name & IS_FOLDER, close[i].size), [NSDate dateWithTimeIntervalSinceReferenceDate:close[i].when], close[i].size)];
    }
    free(all.all), free(close), free(unwanted);
    return out;
}

// Every screenshot, as macOS marks them, for `shots_from`.
static NSArray<NSArray *> *listed_shots(const List *l) {
    NSMutableArray<NSArray *> *out = [NSMutableArray array];
    char path[PATH_MAX];
    for (size_t i = 0; i < l->file_count; i++) {
        @autoreleasepool {
            ListedFile e = l->files[i];
            const char *name = l->names + NAME_AT(e), *ending = strrchr(name, '.');
            static const char *const endings[] = { ".png", ".jpg", ".jpeg", ".heic", ".tiff", ".tif", ".gif", ".pdf", ".mov", ".mp4", NULL };
            bool may_be = false;
            for (const char *const *one = endings; *one && ending && !may_be; one++) may_be = !strcasecmp(ending, *one);
            struct stat st;
            if (!may_be || e.name & IS_FOLDER || !listed_path(l, e.folder, path, sizeof path) || strlcat(path, name, sizeof path) >= sizeof path || getxattr(path, "com.apple.metadata:kMDItemIsScreenCapture", NULL, 0, 0, 0) < 0 || lstat(path, &st)) continue;
            NSDate *made = [NSDate dateWithTimeIntervalSince1970:st.st_birthtimespec.tv_sec], *changed = [NSDate dateWithTimeIntervalSince1970:st.st_mtimespec.tv_sec];
            [out addObject:@[made, @(path), changed, @(st.st_size), tree_of(@(path).pathExtension.lowercaseString)]];
        }
    }
    return out;
}

#pragma mark When it is made and let go of

static double list_clock(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

// All of these belong to the queue that searches, but for `g_list_next` while it is made.
static List g_list, g_list_next;
static bool g_list_mac, g_list_making, g_list_unsaved, g_list_unwanted;
static double g_list_made;
static CFAbsoluteTime g_list_told;
static uint64_t g_list_used;
static NSArray<NSString *> *g_list_asked;
static uint64_t g_list_asked_as, g_list_since;
static NSString *g_list_answer;

static bool asks_mac(NSArray<NSString *> *p) { return ![p[0] isEqualToString:@"screenshots"] && [p[2] componentsSeparatedByString:@"\x1F"][0].length == 3; }

static bool asks_inside(NSArray<NSString *> *p) { return [p[1] isEqualToString:@"w"]; }

static NSArray<NSString *> *find_inside_listed(const List *l, NSString *query, NSString *place, uint64_t mine, void (^so_far)(NSArray<NSString *> *lines));

// To read everything twice would take long, so this waits for the whole list, which only this queue changes.
static void answer_from_inside(NSArray<NSString *> *p) {
    uint64_t mine = g_list_asked_as;
    if (g_list.folder_count && list_clock() - g_list_made <= LIST_FRESH) hand_over(p, find_inside_listed(&g_list, p[4], p[2], mine, ^(NSArray<NSString *> *lines) { hand_over(p, lines, mine); }), mine);
}

static NSString *documents_path(void);

// A folder at home that cannot be listed for the reason `as`. EPERM is what macOS says for a folder the user did not allow.
static NSString *refused_folder(int as) {
    char path[PATH_MAX];
    for (size_t i = 1; i < g_list.folder_count; i++) {
        if (g_list.folders[i].changed || (g_list.folders[i].name & IS_LINK && !led_to(&g_list, (uint32_t)i)) || !listed_path(&g_list, (uint32_t)i, path, sizeof path) || strncmp(path, home_path(), strlen(home_path()))) continue;
        int fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd >= 0) close(fd);
        else if (errno == as) return @(path).stringByStandardizingPath;
    }
    return nil;
}

static void answer_from_list(void) {
    NSArray<NSString *> *p = g_list_asked;
    const List *l = g_list.folder_count ? &g_list : &g_list_next;
    if (!p || atomic_load(&g_asked) != g_list_asked_as || asks_mac(p) != g_list_mac) return;
    if (asks_inside(p)) { answer_from_inside(p); return; }
    pthread_rwlock_rdlock(&g_list_lock);
    NSArray<NSString *> *lines = [p[0] isEqualToString:@"screenshots"] ? shots_from(listed_shots(l), p[4], [p[3] hasPrefix:@"1"], g_list_since)
        : find_listed(l, p[4], [p[1] isEqualToString:@"-"] ? 0 : (char)[p[1] characterAtIndex:0], p[2], [p[0] isEqualToString:@"few"] ? 5 : kListed);
    pthread_rwlock_unlock(&g_list_lock);
    g_list_told = CFAbsoluteTimeGetCurrent();
    // With nothing found it says so only once the list is whole.
    if (!lines.count && !g_list.folder_count) return;
    NSString *all = [lines componentsJoinedByString:@"\n"];
    if ([all isEqualToString:g_list_answer]) return;
    g_list_answer = all;
    hand_over(p, lines, g_list_asked_as);
}

static void let_list_rest(void) {
    uint64_t used = ++g_list_used;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, LIST_REST * (int64_t)NSEC_PER_SEC), search_queue(false), ^{
        if (used != g_list_used || g_list_making) return;
        if (g_list_unsaved && g_list.folder_count) save_list(&g_list, g_list_mac);
        drop_list(&g_list);
        g_list_unsaved = false;
        g_list_made = 0;
        g_list_answer = nil;
        g_list_asked = nil;
    });
}

// Makes the list anew. `whole`: also what is in folders that are the same, for a file can change without its folder.
static void make_list(bool mac, bool whole) {
    static dispatch_queue_t q;
    if (!q) q = dispatch_queue_create("bloodcast.list", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
    if (g_list_making) return;
    g_list_making = true;
    g_list_mac = mac;
    dispatch_async(q, ^{
        static const List none;
        uint64_t before = atomic_load(&g_list_read);
        __block CFAbsoluteTime next = CFAbsoluteTimeGetCurrent() + 0.08;
        list_files(&g_list_next, mac, whole ? &none : &g_list, ^{
            if (CFAbsoluteTimeGetCurrent() < next) return;
            next = CFAbsoluteTimeGetCurrent() + 0.2;
            dispatch_async(search_queue(false), ^{ if (!g_list.folder_count) answer_from_list(); });
        });
        dispatch_async(search_queue(false), ^{
            bool first = !g_list.folder_count;
            drop_list(&g_list);
            g_list = g_list_next;
            g_list_next = (List){};
            g_list_making = false;
            g_list_made = list_clock();
            if (g_list_unwanted) {
                g_list_unwanted = false;
                drop_list(&g_list);
                return;
            }
            g_list_unsaved |= atomic_load(&g_list_read) != before;
            if (first) save_list(&g_list, mac), g_list_unsaved = false;
            if (g_list_asked && asks_mac(g_list_asked) != mac && atomic_load(&g_asked) == g_list_asked_as) look_in_list(g_list_asked, g_list_asked_as, g_list_since);
            else answer_from_list();
            let_list_rest();
        });
    });
}

static void look_in_list(NSArray<NSString *> *p, uint64_t mine, uint64_t since) {
    if (atomic_load(&g_asked) != mine) return;
    bool mac = asks_mac(p);
    g_list_asked = p;
    g_list_asked_as = mine;
    g_list_since = since;
    g_list_answer = nil;
    if (!g_list_making && g_list.folder_count && g_list_mac != mac) {
        if (g_list_unsaved) save_list(&g_list, g_list_mac);
        drop_list(&g_list);
        g_list_unsaved = false;
    }
    if (!g_list_making && !g_list.folder_count) {
        g_list = saved_list(mac);
        g_list_mac = mac;
        g_list_made = 0;
    }
    answer_from_list();
    // What changed lately is asked of every file.
    if (list_clock() - g_list_made > LIST_FRESH) make_list(mac, asks_inside(p) || (![p[0] isEqualToString:@"screenshots"] && !words_in(p[4]).count));
    else let_list_rest();
}

// 1 lists the files now, so that macOS asks for its folders when the user chose that, and not in the middle of a search. 0 forgets the list.
void bloodcast_own_list(uint64_t on) {
    dispatch_async(search_queue(false), ^{
        if (on) {
            g_list_unwanted = false;
            make_list(false, true);
            return;
        }
        g_list_unwanted = g_list_making;
        if (!g_list_making) drop_list(&g_list);
        for (int mac = 0; mac < 2; mac++) {
            NSString *path = list_path(mac);
            unlink(path.fileSystemRepresentation);
            unlink([path stringByAppendingString:@".new"].fileSystemRepresentation);
        }
        NSString *documents = documents_path();
        unlink(documents.fileSystemRepresentation);
        unlink([documents stringByAppendingString:@".new"].fileSystemRepresentation);
    });
}
