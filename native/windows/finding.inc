// Looking for files. Part of files.c.

// --- Looking for files. Windows Search answers at once with what it has listed, where it runs. It leaves out most disks
// and many folders and may be switched off, so Bloodcast goes through the folders itself as well.

// One more than are shown, which tells that there are more: `MOST_FILES` in `look.blood`.
#define LISTED 91
#define SHOTS 3000
// Names older than this are gone through again.
#define FRESH_MS 15000
#define REST_MS 40000
#define IS_FOLDER 0x80000000u
#define PATH_ROOM 4096

typedef struct { uint32_t name, folder; int64_t changed, size; } Entry;
// `real` is where a link leads that is gone into, and 0 for a folder.
typedef struct { uint32_t name, parent, real; } Dir;
typedef struct {
    char scope[16];
    Text names;
    Entry *files;
    uint32_t file_count, file_cap;
    Dir *folders;
    uint32_t folder_count, folder_cap;
    ULONGLONG made_at;
    bool whole;
} Index;

static uint32_t add_name(Index *x, const char *name) {
    uint32_t at = (uint32_t)x->names.len;
    add_bytes(&x->names, name, strlen(name) + 1);
    return at;
}

// A root is its own parent.
static uint32_t add_folder(Index *x, const char *name, uint32_t parent) {
    if (x->folder_count == x->folder_cap) x->folders = need(realloc(x->folders, (x->folder_cap = x->folder_cap ? x->folder_cap * 2 : 1024) * sizeof *x->folders));
    x->folders[x->folder_count] = (Dir){ add_name(x, name), parent, 0 };
    return x->folder_count++;
}

static void add_file(Index *x, uint32_t name, uint32_t folder, const WIN32_FIND_DATAW *e) {
    if (x->file_count == x->file_cap) x->files = need(realloc(x->files, (x->file_cap = x->file_cap ? x->file_cap * 2 : 4096) * sizeof *x->files));
    x->files[x->file_count++] = (Entry){ name, folder, unix_time(e->ftLastWriteTime), (int64_t)((uint64_t)e->nFileSizeHigh << 32 | e->nFileSizeLow) };
}

static void drop_index(Index *x) {
    free(x->names.data), free(x->files), free(x->folders);
    *x = (Index){};
}

// A folder's path, with a slash at the end, and with `real` the one without links. Returns its length, or 0 when it is too long.
static size_t folder_path(const Index *x, uint32_t folder, bool real, char *out, size_t cap) {
    uint32_t way[256], from = 0;
    int depth = 0;
    for (uint32_t at = folder;; at = x->folders[at].parent) {
        if (depth == 256) return 0;
        way[depth++] = at;
        if (real) from = x->folders[at].real;
        if (from || x->folders[at].parent == at) break;
    }
    size_t n = 0;
    while (depth) {
        const char *name = x->names.data + x->folders[way[--depth]].name;
        if (from) name = x->names.data + from, from = 0;
        size_t len = strlen(name);
        if (n + len + 2 > cap) return 0;
        memcpy(out + n, name, len);
        n += len;
        if (!n || out[n - 1] != '/') out[n++] = '/';
    }
    out[n] = 0;
    return n;
}

static const char *name_of(const Index *x, const Entry *e) { return x->names.data + (e->name & ~IS_FOLDER); }

static bool file_path(const Index *x, const Entry *e, char *out, size_t cap) {
    size_t n = folder_path(x, e->folder, false, out, cap);
    return n && snprintf(out + n, cap - n, "%s", name_of(x, e)) < (int)(cap - n);
}

// What programs keep for themselves is nobody's file.
static bool is_clutter(const char *name) {
    static const char *const names[] = { "node_modules", "__pycache__", "site-packages" };
    if (name[0] == '.' || name[0] == '$') return true;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) if (!_stricmp(name, names[i])) return true;
    return false;
}

typedef struct {
    char what[16], place[16];
    char kind;
    bool read;
    char *all, *query;
    const char *left_out; // folders, with 0x1F before each
} Ask;

static SRWLOCK lock = SRWLOCK_INIT;
static CONDITION_VARIABLE came = CONDITION_VARIABLE_INIT;
static char *wanted; // the newest request, until the thread takes it
static bool searching, list_first;
static volatile LONG asked;
static char *found;

static bool is_newer(LONG mine) { return asked != mine; }

static void tell(LONG mine, char *lines) {
    AcquireSRWLockExclusive(&lock);
    bool late = is_newer(mine) || !lines;
    if (late) free(lines);
    else free(found), found = lines;
    ReleaseSRWLockExclusive(&lock);
    if (!late) wake();
}

typedef struct { uint32_t file; double rank; int64_t when; char *path; } Hit;
typedef struct { Hit *all; size_t count, cap; } Hits;

static void add_hit(Hits *h, Hit hit) {
    if (h->count == h->cap) h->all = need(realloc(h->all, (h->cap = h->cap ? h->cap * 2 : 512) * sizeof *h->all));
    h->all[h->count++] = hit;
}

static int best_first(const void *a, const void *b) {
    const Hit *x = a, *y = b;
    if (x->rank != y->rank) return x->rank < y->rank ? 1 : -1;
    return x->file < y->file ? -1 : x->file > y->file;
}

static void sort_hits(Hits *h) { if (h->count) qsort(h->all, h->count, sizeof *h->all, best_first); }

static void drop_hits(Hits *h) {
    for (size_t i = 0; i < h->count; i++) free(h->all[i].path);
    free(h->all);
    *h = (Hits){};
}

static void add_line(Text *out, const char *path, char kind, int64_t when, int64_t size) {
    char *time, *day;
    time_words(when, false, &time, &day);
    addf(out, "\n%s\t%c\t%lld\t%lld\t%s\t%s", path, kind, (long long)when, (long long)size, time, day);
    free(time), free(day);
}

static bool in_place(const char *path, const char *place) {
    if (strcmp(place, "documents")) return true;
    static char *folders[3];
    if (!folders[2]) folders[0] = known_folder(&FOLDERID_Desktop), folders[1] = known_folder(&FOLDERID_Documents), folders[2] = known_folder(&FOLDERID_Downloads);
    for (int i = 0; i < 3; i++) if (folders[i] && is_below(path, folders[i], strlen(folders[i]))) return true;
    return false;
}

static bool is_left_out(const char *path, const char *folders) {
    for (const char *at = folders; at && *at == '\x1F';) {
        size_t n = strcspn(++at, "\x1F");
        if (n && is_below(path, at, n)) return true;
        at += n;
    }
    return false;
}

static bool is_wanted(const char *path, const Ask *ask) { return in_place(path, ask->place) && !is_left_out(path, ask->left_out); }

// Whether files in `folder` are wanted, which can be left out by the path it has without links, too. `known` has 1 for a folder
// that is, 2 for one that is not and 0 for the others.
static bool is_folder_wanted(const Index *x, const Ask *ask, uint8_t *known, uint32_t folder) {
    char path[PATH_ROOM];
    if (!known[folder]) known[folder] = folder_path(x, folder, false, path, sizeof path) && is_wanted(path, ask) && !(*ask->left_out && folder_path(x, folder, true, path, sizeof path) && is_left_out(path, ask->left_out)) ? 1 : 2;
    return known[folder] == 1;
}

// That it was used lately is worth about as much as a better place in the name.
static void weigh_use(Hit *h, int64_t now) {
    int64_t used = last_opened(h->path);
    if (used > h->when) h->when = used;
    double days = fmax(0, (double)(now - h->when) / 86400);
    h->rank += 1.2 / (1 + days / 14);
}

static char *list_hits(const Index *x, Hits *hits, const Ask *ask, LONG mine) {
    size_t most = !strcmp(ask->what, "few") ? 5 : LISTED, listed = 0;
    const char *shown[LISTED];
    char path[PATH_ROOM];
    Text out = {};
    add(&out, ask->all);
    for (size_t i = 0; i < hits->count && listed < most && !is_newer(mine); i++) {
        Hit *h = &hits->all[i];
        if (!h->path) {
            if (!file_path(x, &x->files[h->file], path, sizeof path)) continue;
            h->path = copy_of(path);
        }
        // What is left out may be a folder that was found itself.
        bool again = strpbrk(h->path, "\t\n") || !is_wanted(h->path, ask);
        for (size_t k = 0; k < listed && !again; k++) again = !_stricmp(shown[k], h->path);
        wchar_t *wide = again ? NULL : long_path(h->path);
        WIN32_FILE_ATTRIBUTE_DATA is;
        bool there = wide && GetFileAttributesExW(wide, GetFileExInfoStandard, &is);
        free(wide);
        if (!there) continue;
        bool folder = is.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
        add_line(&out, h->path, folder ? 'd' : letter_of_ending(strrchr(h->path, '/') + 1), h->when, folder ? 0 : (int64_t)((uint64_t)is.nFileSizeHigh << 32 | is.nFileSizeLow));
        shown[listed++] = h->path;
    }
    return out.data;
}

static void add_recent(Hits *hits, const Ask *ask) {
    AcquireSRWLockShared(&opened_lock);
    for (size_t i = 0; i < opened_count; i++) {
        const char *path = opened[i].path;
        if (!is_drive(path) || is_far(path) || strstr(path, "/.") || strstr(path, "/AppData/") || !is_wanted(path, ask)) continue;
        add_hit(hits, (Hit){ UINT32_MAX, (double)opened[i].when, opened[i].when, copy_of(path) });
    }
    ReleaseSRWLockShared(&opened_lock);
}

static bool fits_kind(const Ask *ask, const char *name, bool folder) { return !ask->kind || (folder ? 'd' : letter_of_ending(name)) == ask->kind; }

static char *find_files(const Index *x, const Ask *ask, LONG mine) {
    Hits hits = {};
    Words words, rest;
    split_words(&words, ask->query);
    bool folder = asks_folder(&rest, ask->query);
    int64_t now = unix_now();
    char name[800], path[PATH_ROOM];
    uint8_t *known = *ask->left_out || !strcmp(ask->place, "documents") ? need(calloc(x->folder_count + 1, 1)) : NULL;
    for (uint32_t i = 0; i < x->file_count; i++) {
        const Entry *e = &x->files[i];
        if ((i & 4095) == 0 && is_newer(mine)) break;
        bool dir = e->name & IS_FOLDER;
        double fit = (double)e->changed;
        if (words.count) {
            fold(name_of(x, e), name, sizeof name);
            fit = fit_name(name, &words);
            if (fit < 0 && folder && dir) fit = fit_name(name, &rest);
            if (fit < 0) continue;
        } else if (now - e->changed > 60 * 86400 || (!ask->kind && dir)) continue;
        if (!fits_kind(ask, name_of(x, e), dir) || (known && !is_folder_wanted(x, ask, known, e->folder))) continue;
        add_hit(&hits, (Hit){ i, fit, e->changed, NULL });
    }
    free(known);
    if (words.count) {
        sort_hits(&hits);
        if (hits.count > 4000) hits.count = 4000;
        for (size_t i = 0; i < hits.count && !is_newer(mine); i++) {
            Hit *h = &hits.all[i];
            if (!file_path(x, &x->files[h->file], path, sizeof path)) continue;
            h->path = copy_of(path);
            weigh_use(h, now);
        }
    } else if (!ask->kind) add_recent(&hits, ask);
    sort_hits(&hits);
    char *out = list_hits(x, &hits, ask, mine);
    drop_hits(&hits);
    return out;
}

// --- Windows Search

typedef struct { DBSTATUS path_is, changed_is, kind_is; uint32_t attributes; FILETIME changed; wchar_t path[2048]; } Row;

// Has Windows Search answer `sql`. Returns false when it does not run.
static bool each_row(const wchar_t *sql, LONG mine, void (*each)(void *, const Row *), void *data) {
    IDataInitialize *start = NULL;
    IDBInitialize *source = NULL;
    IDBCreateSession *sessions = NULL;
    IDBCreateCommand *commands = NULL;
    ICommandText *command = NULL;
    IRowset *rows = NULL;
    IAccessor *access = NULL;
    HACCESSOR columns = 0;
    bool done = false;
    wchar_t provider[] = L"Provider=Search.CollatorDSO;Extended Properties='Application=Windows';";
#define PART(i, of, is, kind, room) { .iOrdinal = i, .obValue = offsetof(Row, of), .obStatus = offsetof(Row, is), .dwPart = DBPART_VALUE | DBPART_STATUS, .dwMemOwner = DBMEMOWNER_CLIENTOWNED, .eParamIO = DBPARAMIO_NOTPARAM, .cbMaxLen = room, .wType = kind }
    DBBINDING parts[] = { PART(1, path, path_is, DBTYPE_WSTR, sizeof((Row *)0)->path), PART(2, changed, changed_is, DBTYPE_FILETIME, sizeof(FILETIME)), PART(3, attributes, kind_is, DBTYPE_UI4, sizeof(uint32_t)) };
#undef PART
    if (FAILED(CoCreateInstance(&kDataInitialize, NULL, CLSCTX_INPROC_SERVER, &kIDataInitialize, (void **)&start))) goto end;
    if (FAILED(IDataInitialize_GetDataSource(start, NULL, CLSCTX_INPROC_SERVER, provider, &kDBInitialize, (IUnknown **)&source))) goto end;
    if (FAILED(IDBInitialize_Initialize(source)) || FAILED(IDBInitialize_QueryInterface(source, &kCreateSession, (void **)&sessions))) goto end;
    if (FAILED(IDBCreateSession_CreateSession(sessions, NULL, &kCreateCommand, (IUnknown **)&commands))) goto end;
    if (FAILED(IDBCreateCommand_CreateCommand(commands, NULL, &kCommandText, (IUnknown **)&command))) goto end;
    if (FAILED(ICommandText_SetCommandText(command, &kDefaultDialect, sql))) goto end;
    if (FAILED(ICommandText_Execute(command, NULL, &kRowset, NULL, NULL, (IUnknown **)&rows)) || !rows) goto end;
    if (FAILED(IRowset_QueryInterface(rows, &kAccessor, (void **)&access)) || FAILED(IAccessor_CreateAccessor(access, DBACCESSOR_ROWDATA, 3, parts, 0, &columns, NULL))) goto end;
    done = true;
    HROW handles[64], *some = handles;
    DBCOUNTITEM n = 0;
    Row *row = need(malloc(sizeof *row));
    while (!is_newer(mine) && SUCCEEDED(IRowset_GetNextRows(rows, DB_NULL_HCHAPTER, 0, 64, &n, &some)) && n) {
        for (DBCOUNTITEM i = 0; i < n; i++) if (SUCCEEDED(IRowset_GetData(rows, handles[i], columns, row)) && row->path_is == DBSTATUS_S_OK) each(data, row);
        IRowset_ReleaseRows(rows, n, handles, NULL, NULL, NULL);
    }
    free(row);
    IAccessor_ReleaseAccessor(access, columns, NULL);
end:
    if (access) IAccessor_Release(access);
    if (rows) IRowset_Release(rows);
    if (command) ICommandText_Release(command);
    if (commands) IDBCreateCommand_Release(commands);
    if (sessions) IDBCreateSession_Release(sessions);
    if (source) IDBInitialize_Release(source);
    if (start) IDataInitialize_Release(start);
    return done;
}

static bool search_runs(void) {
    SC_HANDLE all = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT), one = all ? OpenServiceW(all, L"WSearch", SERVICE_QUERY_STATUS) : NULL;
    SERVICE_STATUS is = {};
    bool runs = one && QueryServiceStatus(one, &is) && is.dwCurrentState == SERVICE_RUNNING;
    if (one) CloseServiceHandle(one);
    if (all) CloseServiceHandle(all);
    return runs;
}

// Whether Windows Search has listed all that is at home, and not only some of it so far.
static bool search_has_home(void) {
    ISearchManager *manager = NULL;
    ISearchCatalogManager *catalog = NULL;
    ISearchCrawlScopeManager *scope = NULL;
    CatalogStatus status = CATALOG_STATUS_PAUSED;
    CatalogPausedReason why;
    BOOL has = FALSE;
    Text url = {};
    addf(&url, "file:///%s/", home_dir());
    wchar_t *wide = bc_wide(url.data, url.len);
    for (wchar_t *c = wide ? wide + 8 : NULL; c && *c; c++) if (*c == L'/') *c = L'\\';
    if (SUCCEEDED(CoCreateInstance(&kSearchManager, NULL, CLSCTX_LOCAL_SERVER, &kISearchManager, (void **)&manager)) && SUCCEEDED(ISearchManager_GetCatalog(manager, L"SystemIndex", &catalog)) && SUCCEEDED(ISearchCatalogManager_GetCatalogStatus(catalog, &status, &why)) && status == CATALOG_STATUS_IDLE && SUCCEEDED(ISearchCatalogManager_GetCrawlScopeManager(catalog, &scope))) ISearchCrawlScopeManager_IncludedInCrawlScope(scope, wide, &has);
    if (scope) ISearchCrawlScopeManager_Release(scope);
    if (catalog) ISearchCatalogManager_Release(catalog);
    if (manager) ISearchManager_Release(manager);
    free(wide), free(url.data);
    return has;
}

typedef struct { Hits hits; const Ask *ask; const Words *words, *rest; } Rows;

static void take_row(void *data, const Row *row) {
    Rows *r = data;
    char *path = bc_utf8_path(row->path, NULL), *slash = path ? strrchr(path, '/') : NULL, name[800];
    uint32_t is = row->kind_is == DBSTATUS_S_OK ? row->attributes : 0;
    bool dir = is & FILE_ATTRIBUTE_DIRECTORY;
    if (!slash || !is_rooted(path) || is & FILE_ATTRIBUTE_HIDDEN || strstr(path, "/.") || strstr(path, "/AppData/") || strstr(path, "/node_modules/") || !fits_kind(r->ask, slash + 1, dir) || !is_wanted(path, r->ask)) return free(path);
    int64_t when = row->changed_is == DBSTATUS_S_OK ? unix_time(row->changed) : 0;
    double fit = (double)when;
    if (r->words) {
        fold(slash + 1, name, sizeof name);
        fit = fit_name(name, r->words);
        if (fit < 0 && r->rest && dir) fit = fit_name(name, r->rest);
        if (fit < 0) return free(path);
    }
    add_hit(&r->hits, (Hit){ (uint32_t)r->hits.count, fit, when, path });
}

static void add_typed(Text *sql, const char *word, bool like) {
    for (const char *c = word; *c; c++) {
        if (*c == '\'') add(sql, "''");
        else if (like && strchr("%_[", *c)) addf(sql, "[%c]", *c);
        else if (!like && *c == '"') add(sql, " ");
        else add_bytes(sql, c, 1);
    }
}

// What Windows Search knows, or NULL when it does not run.
static char *find_known(const Ask *ask, LONG mine) {
    if (!search_runs()) return NULL;
    Words words, rest;
    split_words(&words, ask->query);
    bool folder = asks_folder(&rest, ask->query), inside = ask->kind == 'w';
    const Words *w = folder ? &rest : &words;
    if (inside && !words.count) return NULL;
    Text sql = {};
    add(&sql, "SELECT TOP 4000 System.ItemPathDisplay, System.DateModified, System.FileAttributes FROM SystemIndex WHERE SCOPE='file:");
    if (strcmp(ask->place, "mac")) add_typed(&sql, home_dir(), false);
    add(&sql, "'");
    if (inside) {
        add(&sql, " AND CONTAINS(System.Search.Contents, '");
        for (int i = 0; i < words.count; i++) add(&sql, i ? " AND \"" : "\""), add_typed(&sql, words.words[i], false), add(&sql, "*\"");
        add(&sql, "')");
    } else for (int i = 0; i < w->count; i++) add(&sql, " AND System.FileName LIKE '%"), add_typed(&sql, w->words[i], true), add(&sql, "%'");
    add(&sql, " ORDER BY System.DateModified DESC");
    wchar_t *wide = bc_wide(sql.data, sql.len);
    Ask plain = *ask;
    if (inside) plain.kind = 0;
    Rows r = { {}, &plain, inside || !words.count ? NULL : &words, folder ? &rest : NULL };
    bool ran = wide && each_row(wide, mine, take_row, &r);
    free(wide), free(sql.data);
    char *out = NULL;
    if (ran) {
        if (!words.count && !ask->kind) add_recent(&r.hits, ask);
        if (r.words) for (size_t i = 0; i < r.hits.count; i++) weigh_use(&r.hits.all[i], unix_now());
        sort_hits(&r.hits);
        out = list_hits(NULL, &r.hits, &plain, mine);
    }
    drop_hits(&r.hits);
    return out;
}

// --- Inside files

#define INSIDE_MOST (1 << 20)
#define DOCUMENT_MOST (200ll << 20)

static bool says(const char *text, const Words *w) {
    for (int i = 0; i < w->count; i++) {
        const char *at = strstr(text, w->words[i]);
        while (at && !starts_word(text, at)) at = strstr(at + 1, w->words[i]);
        if (!at) return false;
    }
    return true;
}

// What documents say, as long as the thread that looks for files runs.
typedef struct { char *path, *text; int64_t changed; } Said;
static Said *said;
static size_t said_count, said_cap, said_bytes;

static void drop_said(void) {
    for (size_t i = 0; i < said_count; i++) free(said[i].path), free(said[i].text);
    free(said);
    said = NULL, said_count = said_cap = said_bytes = 0;
}

static bool is_document(const char *name) {
    const char *dot = strrchr(name, '.');
    char key[16];
    if (!dot || strlen(dot) > 10) return false;
    snprintf(key, sizeof key, " %s ", dot + 1);
    for (char *c = key; *c; c++) *c = (char)tolower((uint8_t)*c);
    return strstr(" pdf doc docx docm dotx xls xlsx xlsm ppt pptx pptm ppsx odt ods odp rtf epub xps oxps one msg ", key) != NULL;
}

// What the filter that Windows or an app has for such documents reads in it, folded. Empty when there is none or it reads nothing.
static char *document_text(const char *path) {
    static HRESULT (WINAPI *load)(const wchar_t *, IUnknown *, void **);
    static bool looked;
    if (!looked) {
        looked = true;
        HMODULE query = LoadLibraryExW(L"query.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (query) load = (void *)GetProcAddress(query, "LoadIFilter");
    }
    wchar_t *wide = bc_wide_path(path, strlen(path));
    IFilter *filter = NULL;
    Text all = {};
    add(&all, "");
    ULONG flags = 0;
    ULONGLONG until = GetTickCount64() + 10000;
    if (load && wide && SUCCEEDED(load(wide, NULL, (void **)&filter)) && filter) {
        if (SUCCEEDED(IFilter_Init(filter, IFILTER_INIT_CANON_PARAGRAPHS | IFILTER_INIT_CANON_SPACES | IFILTER_INIT_HARD_LINE_BREAKS, 0, NULL, &flags))) {
            STAT_CHUNK chunk;
            for (int wrong = 0; all.len < INSIDE_MOST && GetTickCount64() < until && wrong < 64;) {
                HRESULT got = IFilter_GetChunk(filter, &chunk);
                if (got == FILTER_E_END_OF_CHUNKS) break;
                if (FAILED(got)) { wrong++; continue; }
                if (!(chunk.flags & CHUNK_TEXT)) continue;
                // A word may go on in the next chunk.
                if (chunk.breakType != CHUNK_NO_BREAK) add(&all, " ");
                wchar_t part[2049];
                for (ULONG n = 2048; all.len < INSIDE_MOST && SUCCEEDED(got = IFilter_GetText(filter, &n, part)); n = 2048) {
                    part[n < 2048 ? n : 2048] = 0;
                    char *text = bc_utf8(part, NULL);
                    add(&all, text);
                    free(text);
                    if (got == FILTER_S_LAST_TEXT) break;
                }
            }
        }
        IFilter_Release(filter);
    }
    free(wide);
    char *folded = need(malloc(all.len * 2 + 8));
    fold(all.data, folded, all.len * 2 + 8);
    free(all.data);
    return folded;
}

static bool document_says(const char *path, int64_t changed, const Words *w) {
    for (size_t i = 0; i < said_count; i++) if (said[i].changed == changed && !strcmp(said[i].path, path)) return says(said[i].text, w);
    if (said_bytes > 64u << 20) drop_said();
    if (said_count == said_cap) said = need(realloc(said, (said_cap = said_cap ? said_cap * 2 : 64) * sizeof *said));
    char *text = document_text(path);
    said[said_count++] = (Said){ copy_of(path), text, changed };
    said_bytes += strlen(text);
    return says(text, w);
}

// Whether the text file at `path` has every word. `raw` and `folded` have room for the longest one that is read.
static bool file_says(const char *path, const Words *w, char *raw, char *folded) {
    wchar_t *wide = long_path(path);
    HANDLE file = wide ? CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL) : INVALID_HANDLE_VALUE;
    free(wide);
    DWORD n = 0;
    if (file == INVALID_HANDLE_VALUE) return false;
    bool read = ReadFile(file, raw, INSIDE_MOST, &n, NULL);
    CloseHandle(file);
    if (!read || !n) return false;
    raw[n] = 0;
    const uint8_t *c = (uint8_t *)raw;
    bool little = n >= 2 && c[0] == 0xFF && c[1] == 0xFE, big = n >= 2 && c[0] == 0xFE && c[1] == 0xFF;
    char *text = NULL;
    if (little || big) {
        if (big) for (DWORD i = 0; i + 1 < n; i += 2) { char t = raw[i]; raw[i] = raw[i + 1], raw[i + 1] = t; }
        wchar_t *from = need(calloc(n / 2 + 1, sizeof *from));
        memcpy(from, raw + 2, n / 2 * 2 - 2);
        text = bc_utf8(from, NULL);
        free(from);
    } else if (memchr(raw, 0, n)) return false; // a program, a picture
    else if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw, (int)n, NULL, 0)) {
        // From when every language had letters of its own.
        int m = MultiByteToWideChar(CP_ACP, 0, raw, (int)n, NULL, 0);
        wchar_t *from = need(calloc((size_t)m + 1, sizeof *from));
        MultiByteToWideChar(CP_ACP, 0, raw, (int)n, from, m);
        text = bc_utf8(from, NULL);
        free(from);
    }
    fold(text ? text : raw, folded, 2 * INSIDE_MOST);
    free(text);
    return says(folded, w);
}

// Reads the texts themselves, those that were changed last first. Answers with what there is so far now and then.
static void look_inside(const Index *x, const Ask *ask, LONG mine) {
    Hits hits = {};
    Words words;
    split_words(&words, ask->query);
    uint8_t *known = need(calloc(x->folder_count + 1, 1));
    for (uint32_t i = 0; i < x->file_count; i++) {
        const Entry *e = &x->files[i];
        if (e->name & IS_FOLDER || !e->size) continue;
        char letter = letter_of_ending(name_of(x, e));
        if ((letter == 't' || letter == 'o') && e->size <= (is_document(name_of(x, e)) ? DOCUMENT_MOST : INSIDE_MOST) && is_folder_wanted(x, ask, known, e->folder)) add_hit(&hits, (Hit){ i, (double)e->changed, e->changed, NULL });
    }
    free(known);
    sort_hits(&hits);
    char path[PATH_ROOM], *raw = need(malloc(INSIDE_MOST + 2)), *folded = need(malloc(2 * INSIDE_MOST + 8));
    Text out = {};
    add(&out, ask->all);
    size_t listed = 0, told = 0;
    ULONGLONG next = GetTickCount64() + 100, step = 200;
    for (size_t i = 0; words.count && i < hits.count && listed < LISTED && !is_newer(mine); i++) {
        const Entry *e = &x->files[hits.all[i].file];
        if (!file_path(x, e, path, sizeof path) || strpbrk(path, "\t\n") || !is_wanted(path, ask)) continue;
        if (is_document(name_of(x, e)) ? document_says(path, e->changed, &words) : file_says(path, &words, raw, folded)) add_line(&out, path, letter_of_ending(name_of(x, e)), e->changed, e->size), listed++;
        if (listed > told && GetTickCount64() > next) {
            tell(mine, copy_of(out.data));
            told = listed;
            next = GetTickCount64() + step;
            step *= 2;
        }
    }
    free(raw), free(folded);
    drop_hits(&hits);
    tell(mine, out.data);
}

// --- Screenshots. Nothing marks them but their names and where they are.

static bool is_shot(const char *folder, const char *name) {
    static const char *const names[] = { "screenshot", "screen shot", "screen recording", "snip ", "bildschirmfoto", "bildschirmaufnahme", "capture d'ecran", "captura de", "schermata", "schermafbeelding", "schermopname", "skarmbild", "skaermbillede", "skjermbilde", "nayttokuva", "zrzut ekranu", "snimek obrazovky", "ekran goruntusu", "снимок экрана", "знімок екрана", "スクリーンショット", "屏幕截图", "螢幕擷取", "스크린샷", "sharex", "greenshot" };
    char plain[800];
    fold(name, plain, sizeof plain);
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) if (!strncmp(plain, names[i], strlen(names[i]))) return true;
    static const char *const folders[] = { "screenshots", "screen recordings", "bildschirmfotos", "captures d'ecran", "capturas de pantalla", "capturas de ecra", "schermate", "schermafbeeldingen", "снимки экрана", "スクリーンショット", "屏幕截图", "螢幕擷取畫面", "스크린샷" };
    fold(folder, plain, sizeof plain);
    for (size_t i = 0; i < sizeof folders / sizeof *folders; i++) if (!strcmp(plain, folders[i])) return true;
    return false;
}

static char *find_shots(const Index *x, const Ask *ask, LONG mine) {
    Hits hits = {};
    Words words;
    split_words(&words, ask->query);
    char path[PATH_ROOM];
    for (uint32_t i = 0; i < x->file_count; i++) {
        const Entry *e = &x->files[i];
        if ((i & 4095) == 0 && is_newer(mine)) break;
        if (e->name & IS_FOLDER) continue;
        char kind = letter_of_ending(name_of(x, e));
        if ((kind != 'i' && kind != 'v') || !is_shot(x->names.data + x->folders[e->folder].name, name_of(x, e)) || !file_path(x, e, path, sizeof path) || strpbrk(path, "\t\n") || !is_there(path)) continue;
        add_hit(&hits, (Hit){ i, (double)e->changed, e->changed, copy_of(path) });
    }
    sort_hits(&hits);
    Text out = {};
    add(&out, ask->all);
    char **unread = need(calloc(401, sizeof *unread));
    size_t to_read = 0, listed = 0;
    for (size_t i = 0; i < hits.count && !is_newer(mine); i++) {
        Hit *h = &hits.all[i];
        char kind = letter_of_ending(h->path), *text = kind == 'i' ? bc_text_in(h->path, h->when) : NULL;
        if (!text && kind == 'i' && to_read < 400) unread[to_read++] = copy_of(h->path);
        bool fits = true;
        if (words.count) {
            // A word fits its name, the text in it, or the day it was taken, as "friday", "yesterday" or "december".
            static const char *const days[] = { "sunday", "monday", "tuesday", "wednesday", "thursday", "friday", "saturday" }, *const months[] = { "january", "february", "march", "april", "may", "june", "july", "august", "september", "october", "november", "december" };
            SYSTEMTIME then = local_time(h->when);
            char *time, *day;
            time_words(h->when, false, &time, &day);
            wchar_t *wide = date_in(then, NULL);
            char *spelled = bc_utf8(wide, NULL);
            Text all = {};
            addf(&all, "%s %s %s %d %s %d %s %s", strrchr(h->path, '/') + 1, text ? text : "", days[then.wDayOfWeek], then.wDay, months[then.wMonth - 1], then.wYear, day, spelled);
            char *plain = need(malloc(all.len * 2 + 8));
            fold(all.data, plain, all.len * 2 + 8);
            for (int k = 0; k < words.count; k++) fits &= strstr(plain, words.words[k]) != NULL;
            free(time), free(day), free(wide), free(spelled), free(all.data), free(plain);
        }
        free(text);
        if (fits && listed < SHOTS) add_line(&out, h->path, kind, h->when, x->files[h->file].size), listed++;
    }
    drop_hits(&hits);
    if (ask->read && to_read && !is_newer(mine)) bc_read_texts(unread);
    else {
        for (size_t i = 0; i < to_read; i++) free(unread[i]);
        free(unread);
    }
    return out.data;
}

// --- The thread that does it

typedef struct { Ask ask; char *text; LONG mine; } Job;

static void take(Job *j, char *text, LONG mine) {
    free(j->text), free(j->ask.all);
    *j = (Job){ { .all = copy_of(text) }, text, mine };
    char *rest = text, *part[5] = {};
    for (int i = 0; i < 5; i++) part[i] = i < 4 ? next_part(&rest, "\n") : rest;
    for (char *c = j->ask.all; *c; c++) if (*c == '\n') *c = '\t';
    snprintf(j->ask.what, sizeof j->ask.what, "%s", part[0] ? part[0] : "");
    j->ask.kind = part[1] && *part[1] != '-' ? *part[1] : 0;
    char *folders = part[2] ? strchr(part[2], '\x1F') : NULL;
    snprintf(j->ask.place, sizeof j->ask.place, "%.*s", (int)(folders ? folders - part[2] : 15), part[2] ? part[2] : "");
    j->ask.left_out = folders ? folders : "";
    j->ask.read = part[3] && *part[3] == '1';
    j->ask.query = part[4] ? part[4] : "";
}

// The user's documents are in the home folder too.
static const char *scope_of(const Ask *ask) { return !strcmp(ask->place, "mac") ? "mac" : "home"; }

// Goes on with what the user has typed since. Returns whether it did.
static bool catch_up(Job *j) {
    if (!is_newer(j->mine)) return false;
    AcquireSRWLockExclusive(&lock);
    char *text = wanted;
    LONG mine = asked;
    wanted = NULL;
    ReleaseSRWLockExclusive(&lock);
    if (!text) return false;
    take(j, text, mine);
    return true;
}

static void answer(const Index *x, const Job *j) {
    if (is_newer(j->mine)) return;
    if (j->ask.kind == 'w') {
        if (x->whole) look_inside(x, &j->ask, j->mine);
        return;
    }
    tell(j->mine, !strcmp(j->ask.what, "screenshots") ? find_shots(x, &j->ask, j->mine) : find_files(x, &j->ask, j->mine));
}

static char *final_path(const wchar_t *path) {
    HANDLE file = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (file == INVALID_HANDLE_VALUE) return NULL;
    DWORD n = GetFinalPathNameByHandleW(file, NULL, 0, VOLUME_NAME_DOS);
    wchar_t *real = need(calloc(n + 1, sizeof *real));
    n = n ? GetFinalPathNameByHandleW(file, real, n + 1, VOLUME_NAME_DOS) : 0;
    CloseHandle(file);
    wchar_t *from = real;
    if (!wcsncmp(from, L"\\\\?\\UNC\\", 8)) from += 6, *from = L'\\';
    else if (!wcsncmp(from, L"\\\\?\\", 4)) from += 4;
    char *out = n ? bc_utf8_path(from, NULL) : NULL;
    free(real);
    return out;
}

static void add_root(Index *x, char *path) {
    bool has = !path || !is_drive(path) || is_far(path) || !is_there(path);
    for (uint32_t i = 0; i < x->folder_count && !has; i++) {
        const char *root = x->names.data + x->folders[i].name;
        has = is_below(path, root, strlen(root));
    }
    if (!has) add_folder(x, path, x->folder_count);
    free(path);
}

typedef struct { char **all; size_t count; } Places;

static bool has_place(const char *path, const char *other) { return is_below(path, other, strlen(other)) || is_below(other, path, strlen(path)); }

// A link that leads out of everything that is listed is gone into, as when Documents was moved to another disk.
static void follow_link(Index *x, uint32_t file, uint32_t roots, Places *led) {
    char path[PATH_ROOM];
    if (!file_path(x, &x->files[file], path, sizeof path)) return;
    wchar_t *wide = long_path(path);
    char *real = wide ? final_path(wide) : NULL;
    free(wide);
    bool has = !real || is_far(real) || strlen(real) < 4;
    for (uint32_t i = 0; i < roots && !has; i++) has = has_place(real, x->names.data + x->folders[i].name);
    for (size_t i = 0; i < led->count && !has; i++) has = has_place(real, led->all[i]);
    if (has) return free(real);
    char *name = copy_of(name_of(x, &x->files[file]));
    uint32_t folder = add_folder(x, name, x->files[file].folder);
    x->folders[folder].real = add_name(x, real);
    x->files[file].name = x->folders[folder].name | IS_FOLDER;
    led->all = need(realloc(led->all, (led->count + 1) * sizeof *led->all));
    led->all[led->count++] = real;
    free(name);
}

static void add_roots(Index *x, bool all) {
    if (all) {
        DWORD disks = GetLogicalDrives();
        for (int i = 0; i < 26; i++) {
            wchar_t root[] = { (wchar_t)(L'A' + i), L':', L'\\', 0 };
            UINT kind = disks >> i & 1 ? GetDriveTypeW(root) : DRIVE_NO_ROOT_DIR;
            if (kind == DRIVE_FIXED || kind == DRIVE_REMOVABLE || kind == DRIVE_RAMDISK) add_root(x, bc_utf8_path(root, NULL));
        }
        return;
    }
    add_root(x, copy_of(home_dir()));
    // Each of these may have been moved elsewhere.
    static const KNOWNFOLDERID *const own[] = { &FOLDERID_Desktop, &FOLDERID_Documents, &FOLDERID_Downloads, &FOLDERID_Pictures, &FOLDERID_Music, &FOLDERID_Videos, &FOLDERID_SkyDrive };
    for (size_t i = 0; i < sizeof own / sizeof *own; i++) add_root(x, known_folder(own[i]));
}

// Goes through the folders. Answers with what there is so far after a moment, and then less and less often.
static void go_through(Index *x, Job *j, bool quiet) {
    char path[PATH_ROOM], scope[16], name[MAX_PATH * 3 + 1];
    wchar_t windows[MAX_PATH] = L"";
    GetWindowsDirectoryW(windows, MAX_PATH);
    char *system = bc_utf8_path(windows, NULL);
    strcpy_s(scope, sizeof scope, scope_of(&j->ask));
    drop_index(x);
    strcpy_s(x->scope, sizeof x->scope, scope);
    bool all = !strcmp(scope, "mac"), followed = all, whole = true;
    add_roots(x, all);
    uint32_t roots = x->folder_count, *links = NULL;
    size_t link_count = 0, link_cap = 0;
    Places led = {};
    ULONGLONG next = GetTickCount64() + 120, step = 250;
    for (uint32_t at = 0;; at++) {
        if (at >= x->folder_count && !followed) {
            followed = true;
            for (size_t i = 0; i < link_count; i++) follow_link(x, links[i], roots, &led);
        }
        if (at >= x->folder_count) break;
        if (catch_up(j)) {
            if (strcmp(scope_of(&j->ask), scope)) { whole = false; break; }
            next = 0;
            quiet = false;
        }
        size_t len = folder_path(x, at, false, path, sizeof path - 2);
        if (!len || (all && is_below(path, system, strlen(system)))) continue;
        memcpy(path + len, "*", 2);
        wchar_t *wide = long_path(path);
        WIN32_FIND_DATAW e;
        HANDLE dir = wide ? FindFirstFileExW(wide, FindExInfoBasic, &e, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH) : INVALID_HANDLE_VALUE;
        free(wide);
        if (dir == INVALID_HANDLE_VALUE) continue;
        do {
            if (e.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM) || x->names.len > 1u << 30) continue;
            if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, e.cFileName, -1, name, sizeof name, NULL, NULL) || is_clutter(name)) continue;
            if (!(e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) add_file(x, add_name(x, name), at, &e);
            // What OneDrive keeps elsewhere is marked too, but is no link.
            else if (e.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT && IsReparseTagNameSurrogate(e.dwReserved0)) {
                if (link_count == link_cap) links = need(realloc(links, (link_cap = link_cap ? link_cap * 2 : 64) * sizeof *links));
                links[link_count++] = x->file_count;
                add_file(x, add_name(x, name) | IS_FOLDER, at, &e);
            } else {
                uint32_t folder = add_folder(x, name, at);
                add_file(x, x->folders[folder].name | IS_FOLDER, at, &e);
            }
        } while (FindNextFileW(dir, &e));
        FindClose(dir);
        if (!quiet && GetTickCount64() > next) {
            answer(x, j);
            next = GetTickCount64() + step;
            step *= 2;
        }
    }
    x->whole = whole;
    x->made_at = GetTickCount64();
    for (size_t i = 0; i < led.count; i++) free(led.all[i]);
    free(led.all), free(links), free(system);
}

static DWORD WINAPI search(void *unused) {
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    Index x = {};
    Job j = {};
    AcquireSRWLockExclusive(&lock);
    for (;;) {
        ULONGLONG until = GetTickCount64() + REST_MS;
        for (ULONGLONG now; !wanted && !list_first && (now = GetTickCount64()) < until;) SleepConditionVariableSRW(&came, &lock, (DWORD)(until - now), 0);
        if (!wanted && !list_first) break;
        char *text = wanted;
        LONG mine = asked;
        wanted = NULL;
        list_first = false;
        ReleaseSRWLockExclusive(&lock);
        bool nobody = !text;
        // Nobody reads the answer to what nobody asked.
        take(&j, nobody ? copy_of("files\n-\nhome\n0\n") : text, nobody ? mine - 1 : mine);
        note_opened();
        bool known = x.whole && !strcmp(x.scope, scope_of(&j.ask)), fresh = known && GetTickCount64() - x.made_at <= FRESH_MS, final = false;
        if (nobody) fresh = known;
        // To read everything twice would take long.
        else if (known && (fresh || j.ask.kind != 'w')) answer(&x, &j);
        else if (strcmp(j.ask.what, "screenshots")) {
            char *out = find_known(&j.ask, mine);
            final = out && j.ask.kind == 'w' && strcmp(scope_of(&j.ask), "mac") && search_has_home();
            // Nothing so far is no answer.
            if (out && (final || strchr(out, '\n'))) tell(mine, out);
            else free(out);
        }
        if (!fresh && !final) {
            do go_through(&x, &j, known);
            while (!x.whole);
            answer(&x, &j);
        }
        AcquireSRWLockExclusive(&lock);
    }
    searching = false;
    ReleaseSRWLockExclusive(&lock);
    drop_index(&x);
    free(j.text), free(j.ask.all);
    CoUninitialize();
    return 0;
}

// The caller holds the lock.
static void start_search(void) {
    if (!searching) searching = start_thread(search, NULL);
    WakeAllConditionVariable(&came);
}

// Looks for files, in the background. `what` is, line by line: "files", "few" or "screenshots", what kind of file as a
// letter or "-", the place, whether to read the text in screenshots, and the query. A newer request takes the place of
// an older one, and an empty one only ends that. The outcome comes through `bloodcast_found`, more than once while the folders are gone through.
void bloodcast_look_for(const uint8_t *what, size_t len) {
    AcquireSRWLockExclusive(&lock);
    InterlockedIncrement(&asked);
    free(wanted), free(found);
    found = NULL;
    wanted = len ? text_of(what, len) : NULL;
    if (len) start_search();
    ReleaseSRWLockExclusive(&lock);
}

// Writes what was found, once: a line with the request, its parts separated by tabs, then for each file its path, kind,
// time, size, and the time of day and the day in words. Returns the length, or 0 while there is nothing new. When `out` is too small it only returns the length.
uint64_t bloodcast_found(uint8_t *out, size_t cap) {
    AcquireSRWLockExclusive(&lock);
    size_t n = found ? strlen(found) : 0;
    if (n && n <= cap) {
        memcpy(out, found, n);
        free(found);
        found = NULL;
    }
    ReleaseSRWLockExclusive(&lock);
    return n;
}

// 1 lists the files now, before anybody asks for one. The list goes by itself once nobody has asked for a while, and nothing of it
// is on the disk, so there is nothing to forget.
void bloodcast_own_list(uint64_t on) {
    if (!on) return;
    AcquireSRWLockExclusive(&lock);
    list_first = true;
    start_search();
    ReleaseSRWLockExclusive(&lock);
}
