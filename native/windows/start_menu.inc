// The Start menu. Part of windows.c.

// --- The Start menu

static App *g_start;
static size_t g_start_count;
static ULONGLONG g_start_read;
static SRWLOCK g_start_lock = SRWLOCK_INIT;

static void read_start(const wchar_t *folder, int deep) {
    WIN32_FIND_DATAW found;
    wchar_t path[2048];
    if (swprintf(path, 2048, L"%ls\\*", folder) < 0) return;
    HANDLE all = FindFirstFileW(path, &found);
    if (all == INVALID_HANDLE_VALUE) return;
    do {
        if (found.cFileName[0] == L'.' || swprintf(path, 2048, L"%ls\\%ls", folder, found.cFileName) < 0) continue;
        size_t n = wcslen(path);
        App a = {};
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (deep < 6) read_start(path, deep + 1); continue; }
        if (n < 5 || _wcsicmp(path + n - 4, L".lnk") || !read_link(path, &a)) { free_app(&a); continue; }
        App *more = realloc(g_start, (g_start_count + 1) * sizeof *more);
        if (!more) { free_app(&a); continue; }
        g_start = more;
        g_start[g_start_count++] = a;
    } while (FindNextFileW(all, &found));
    FindClose(all);
}

// An app may have been installed since the Start menu was read, but not every second.
static void have_start(void) {
    if (g_start_read && GetTickCount64() - g_start_read < 60000) return;
    for (size_t i = 0; i < g_start_count; i++) free_app(&g_start[i]);
    g_start_count = 0;
    for (int i = 0; i < 2; i++) {
        wchar_t *folder = NULL;
        if (SUCCEEDED(SHGetKnownFolderPath(i ? &FOLDERID_CommonPrograms : &FOLDERID_Programs, 0, NULL, &folder))) read_start(folder, 0);
        CoTaskMemFree(folder);
    }
    g_start_read = GetTickCount64();
}

static char *path_of_app(const wchar_t *file, const wchar_t *id) {
    if (id && wcschr(id, L'!')) {
        wchar_t path[512];
        return swprintf(path, 512, L"%ls%ls", STORE, id) > 0 ? bc_utf8_path(path, NULL) : NULL;
    }
    AcquireSRWLockExclusive(&g_start_lock);
    have_start();
    const App *best = NULL;
    int rank = 0;
    for (size_t i = 0; i < g_start_count; i++) {
        const App *a = &g_start[i];
        bool same = file && a->file && !_wcsicmp(a->file, file);
        // A shortcut that gives its program something to open is another thing, but better than none.
        int fit = id && a->id && !_wcsicmp(a->id, id) ? 3 : !same ? 0 : a->args ? 1 : 2;
        if (fit > rank) { rank = fit; best = a; }
    }
    char *out = best ? bc_utf8_path(best->link, NULL) : file ? bc_utf8_path(file, NULL) : NULL;
    ReleaseSRWLockExclusive(&g_start_lock);
    return out;
}

char *bc_app_of(HWND window) {
    bool in = com_in();
    DWORD pid = owner_of(window);
    wchar_t *file = file_of(pid), *id = id_of(window, pid);
    char *out = path_of_app(file, id);
    free(file);
    free(id);
    com_out(in);
    return out;
}

// What a program calls itself, or the name of its file.
static char *name_of(const wchar_t *file, const wchar_t *id) {
    if (id && wcschr(id, L'!')) {
        wchar_t path[512];
        wchar_t *name = swprintf(path, 512, L"%ls%ls", STORE, id) > 0 ? fact_of_store(path, NULL) : NULL;
        char *out = name ? line_of(name) : NULL;
        free(name);
        if (out) return out;
    }
    if (!file) return _strdup("");
    DWORD none, size = GetFileVersionInfoSizeW(file, &none);
    void *facts = size ? malloc(size) : NULL;
    struct { WORD language, page; } *lang = NULL;
    wchar_t *name = NULL, key[64];
    UINT n = 0;
    char *out = NULL;
    if (facts && GetFileVersionInfoW(file, 0, size, facts) && VerQueryValueW(facts, L"\\VarFileInfo\\Translation", (void **)&lang, &n) && n >= sizeof *lang) {
        swprintf(key, 64, L"\\StringFileInfo\\%04x%04x\\FileDescription", lang->language, lang->page);
        if (VerQueryValueW(facts, key, (void **)&name, &n) && n > 1 && name[0]) out = line_of(name);
    }
    free(facts);
    if (out && out[strspn(out, " ")]) return out;
    free(out);
    wchar_t *own = _wcsdup(PathFindFileNameW(file));
    PathRemoveExtensionW(own);
    out = line_of(own);
    free(own);
    return out;
}
