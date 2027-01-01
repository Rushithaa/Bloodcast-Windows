// The apps there are. Part of files.c.

// --- Apps

typedef struct { char *name, *path, *words, *target; } App;
typedef struct { App *all; size_t count, cap; } Apps;

static void add_app(Apps *a, App app) {
    if (a->count == a->cap) a->all = need(realloc(a->all, (a->cap = a->cap ? a->cap * 2 : 128) * sizeof *a->all));
    a->all[a->count++] = app;
}

static void drop_apps(Apps *a) {
    for (size_t i = 0; i < a->count; i++) free(a->all[i].name), free(a->all[i].path), free(a->all[i].words), free(a->all[i].target);
    free(a->all);
    *a = (Apps){};
}

static bool has_name(const Apps *a, const char *name) {
    for (size_t i = 0; i < a->count; i++) if (!_stricmp(a->all[i].name, name)) return true;
    return false;
}

static bool has_target(const Apps *a, const char *target) {
    for (size_t i = 0; target && i < a->count; i++) if (a->all[i].target && !_stricmp(a->all[i].target, target)) return true;
    return false;
}

static bool is_one_of(const wchar_t *ending, const wchar_t *const *endings) {
    for (; *endings; endings++) if (!_wcsicmp(ending, *endings)) return true;
    return false;
}

// The name that Explorer shows, in the user's language, without the ending of a shortcut or a program. To free.
static char *shown_name(const wchar_t *path) {
    static const wchar_t *const endings[] = { L".lnk", L".exe", L".url", L".appref-ms", NULL };
    SHFILEINFOW is = {};
    if (!SHGetFileInfoW(path, 0, &is, sizeof is, SHGFI_DISPLAYNAME) || !*is.szDisplayName) return NULL;
    const wchar_t *ending = PathFindExtensionW(path);
    size_t n = wcslen(is.szDisplayName), cut = wcslen(ending);
    if (is_one_of(ending, endings) && n > cut && !_wcsicmp(is.szDisplayName + n - cut, ending)) is.szDisplayName[n - cut] = 0;
    char *name = bc_utf8(is.szDisplayName, NULL);
    one_line(name);
    return name;
}

// What a program says it is called: "Google Chrome" for chrome.exe. To free, or NULL.
static char *described(const wchar_t *path) {
    DWORD unused, size = GetFileVersionInfoSizeW(path, &unused);
    void *data = size ? malloc(size) : NULL;
    char *name = NULL;
    struct { WORD language, page; } *tongues;
    UINT n;
    if (data && GetFileVersionInfoW(path, 0, size, data) && VerQueryValueW(data, L"\\VarFileInfo\\Translation", (void **)&tongues, &n) && n >= sizeof *tongues) {
        wchar_t key[80], *value;
        _snwprintf_s(key, 80, _TRUNCATE, L"\\StringFileInfo\\%04x%04x\\FileDescription", tongues->language, tongues->page);
        if (VerQueryValueW(data, key, (void **)&value, &n) && n > 1 && *value) name = bc_utf8(value, NULL);
    }
    free(data);
    one_line(name);
    if (name && !name[strspn(name, " ")]) free(name), name = NULL;
    return name;
}

// What stands beside an app in the Start menu and is none: its uninstaller, its manual, its website.
static bool is_beside_app(const char *name, const wchar_t *target, const wchar_t *args) {
    static const wchar_t *const papers[] = { L".txt", L".chm", L".hlp", L".htm", L".html", L".pdf", L".rtf", L".doc", L".docx", L".md", L".ini", L".log", L".url", L".xml", NULL };
    const wchar_t *file = target ? PathFindFileNameW(target) : L"";
    if (StrStrIA(name, "uninstall") || StrStrIA(name, "deinstall") || !_wcsnicmp(file, L"unins", 5) || is_one_of(PathFindExtensionW(file), papers)) return true;
    return !_wcsicmp(file, L"msiexec.exe") && args && (StrStrIW(args, L"/x") || StrStrIW(args, L"/uninstall"));
}

static char *stem_of(const wchar_t *path) {
    wchar_t *name = wide_copy(PathFindFileNameW(path));
    PathRemoveExtensionW(name);
    char *out = bc_utf8(name, NULL);
    free(name);
    return out;
}

static void add_other_word(Text *words, const char *name, const char *word) {
    if (!*word || StrStrIA(name, word) || StrStrIA(words->data, word)) return;
    if (words->len) add(words, " ");
    add(words, word);
}

static bool is_folder(const wchar_t *path) {
    DWORD is = GetFileAttributesW(path);
    return is != INVALID_FILE_ATTRIBUTES && is & FILE_ATTRIBUTE_DIRECTORY;
}

// The shortcuts in `folder`, and with `deep` those in the folders in it, or else the programs beside them.
static void list_shortcuts(Apps *apps, Apps *beside, const wchar_t *folder, int deep, bool programs) {
    wchar_t at[1200];
    WIN32_FIND_DATAW e;
    _snwprintf_s(at, 1200, _TRUNCATE, L"%ls\\*", folder);
    HANDLE dir = FindFirstFileExW(at, FindExInfoBasic, &e, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    if (dir == INVALID_HANDLE_VALUE) return;
    do {
        if (e.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN || e.cFileName[0] == L'.') continue;
        _snwprintf_s(at, 1200, _TRUNCATE, L"%ls\\%ls", folder, e.cFileName);
        if (e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (deep) list_shortcuts(apps, beside, at, deep - 1, programs);
            continue;
        }
        const wchar_t *ending = PathFindExtensionW(e.cFileName);
        bool link = !_wcsicmp(ending, L".lnk"), site = !_wcsicmp(ending, L".url"), program = programs && !_wcsicmp(ending, L".exe");
        if (!link && !site && !program && _wcsicmp(ending, L".appref-ms")) continue;
        wchar_t *args = NULL, *target = link ? target_of(at, &args) : program ? wide_copy(at) : NULL;
        char *name = program ? described(at) : NULL;
        if (!name) name = shown_name(at);
        if (!name) name = stem_of(at);
        bool none = is_beside_app(name, target, args) || (target && is_folder(target)), plain = !(args && *args);
        if (site) {
            // A game is started by an address too, but a website is no app.
            wchar_t url[1024] = L"";
            GetPrivateProfileStringW(L"InternetShortcut", L"URL", L"", url, 1024, at);
            none = !*url || !_wcsnicmp(url, L"http", 4) || !_wcsnicmp(url, L"file:", 5);
        }
        char *path = bc_utf8_path(at, NULL), *file = stem_of(at), *exe = target && plain ? stem_of(target) : copy_of(""), *leads = target ? bc_utf8_path(target, NULL) : NULL;
        // Once for this user and once for all of them.
        for (size_t i = 0; i < apps->count && !none && plain && leads; i++) none = apps->all[i].target && !_stricmp(apps->all[i].target, leads) && !strcmp(apps->all[i].name, name);
        Text words = {};
        add(&words, "");
        add_other_word(&words, name, file);
        add_other_word(&words, name, exe);
        one_line(words.data);
        add_app(none ? beside : apps, (App){ name, path, words.data, leads });
        free(file), free(exe), free(target), free(args);
    } while (FindNextFileW(dir, &e));
    FindClose(dir);
}

static void list_in(Apps *apps, Apps *beside, const KNOWNFOLDERID *id, int deep, bool programs) {
    wchar_t *folder = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, NULL, &folder))) list_shortcuts(apps, beside, folder, deep, programs);
    CoTaskMemFree(folder);
}

// The Start menu. What comes from the Store has no shortcut there.
static void list_start_menu(Apps *apps, Apps *beside) {
    list_in(apps, beside, &FOLDERID_Programs, 6, false);
    list_in(apps, beside, &FOLDERID_CommonPrograms, 6, false);
    IShellItem *folder = NULL;
    IEnumShellItems *all = NULL;
    Apps store = {};
    if (SUCCEEDED(SHGetKnownFolderItem(&FOLDERID_AppsFolder, KF_FLAG_DONT_VERIFY, NULL, &IID_IShellItem, (void **)&folder)) && SUCCEEDED(IShellItem_BindToHandler(folder, NULL, &BHID_EnumItems, &IID_IEnumShellItems, (void **)&all))) {
        for (IShellItem *one = NULL; IEnumShellItems_Next(all, 1, &one, NULL) == S_OK; IShellItem_Release(one)) {
            wchar_t *shown = NULL, *id = NULL;
            if (SUCCEEDED(IShellItem_GetDisplayName(one, SIGDN_NORMALDISPLAY, &shown)) && SUCCEEDED(IShellItem_GetDisplayName(one, SIGDN_PARENTRELATIVEPARSING, &id))) {
                char *name = bc_utf8(shown, NULL), *key = bc_utf8_path(id, NULL);
                one_line(name);
                bool packaged = strchr(key, '!'), none = !*name || strstr(key, "://") || strpbrk(key, "\t\n") || (!packaged && (is_beside_app(name, id, NULL) || has_name(beside, name) || has_name(apps, name)));
                Text path = {};
                addf(&path, "shell:AppsFolder/%s", key);
                if (none) free(name), free(path.data);
                else add_app(&store, (App){ name, path.data, copy_of(""), NULL });
                free(key);
            }
            CoTaskMemFree(shown), CoTaskMemFree(id);
        }
    }
    if (all) IEnumShellItems_Release(all);
    if (folder) IShellItem_Release(folder);
    for (size_t i = 0; i < store.count; i++) add_app(apps, store.all[i]);
    free(store.all);
}

// The apps of the Start menu: a line each with the name, the path of the shortcut or `shell:AppsFolder/ID`, and other words
// for it, apart by tabs. Returns how long that is, and writes it when it fits.
uint64_t bloodcast_installed_apps(uint8_t *out, size_t cap) {
    // Asked for twice, first for the length.
    static char *kept;
    if (!kept) {
        use_com();
        Apps apps = {}, beside = {};
        list_start_menu(&apps, &beside);
        Text all = {};
        add(&all, "");
        for (size_t i = 0; i < apps.count; i++) addf(&all, "%s\t%s\t%s\n", apps.all[i].name, apps.all[i].path, apps.all[i].words);
        drop_apps(&apps), drop_apps(&beside);
        kept = all.data;
    }
    size_t n = strlen(kept);
    if (n > cap) return n;
    bc_give(kept, n, out, cap);
    free(kept);
    kept = NULL;
    return n;
}

// Programs on the desktop, and those that registered themselves to be started by name and have no shortcut in the Start menu.
static char *find_far_apps(const char *unused) {
    Apps linked = {}, beside = {}, more = {};
    list_start_menu(&linked, &beside);
    list_in(&more, &beside, &FOLDERID_Desktop, 0, true);
    list_in(&more, &beside, &FOLDERID_PublicDesktop, 0, true);
    wchar_t windows[MAX_PATH] = L"", common[MAX_PATH] = L"", key[256], value[1024];
    GetWindowsDirectoryW(windows, MAX_PATH);
    ExpandEnvironmentStringsW(L"%CommonProgramFiles%", common, MAX_PATH);
    static const struct { HKEY root; REGSAM view; } places[] = { { HKEY_CURRENT_USER, 0 }, { HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY }, { HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY } };
    for (int i = 0; i < 3; i++) {
        HKEY paths;
        if (RegOpenKeyExW(places[i].root, L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths", 0, KEY_READ | places[i].view, &paths)) continue;
        for (DWORD k = 0, n = 256; !RegEnumKeyExW(paths, k, key, &n, NULL, NULL, NULL, NULL); k++, n = 256) {
            DWORD size = sizeof value;
            if (RegGetValueW(paths, key, NULL, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, NULL, value, &size)) continue;
            PathUnquoteSpacesW(value);
            // Most of those that belong to Windows are parts of something else.
            if (_wcsicmp(PathFindExtensionW(value), L".exe") || PathIsRelativeW(value) || !_wcsnicmp(value, windows, wcslen(windows)) || !_wcsnicmp(value, common, wcslen(common)) || GetFileAttributesW(value) == INVALID_FILE_ATTRIBUTES) continue;
            char *name = described(value), *path = bc_utf8_path(value, NULL);
            if (name && !is_beside_app(name, value, NULL)) add_app(&more, (App){ name, path, NULL, copy_of(path) });
            else free(name), free(path);
        }
        RegCloseKey(paths);
    }
    Text all = {};
    add(&all, "");
    for (size_t i = 0; i < more.count; i++) {
        App *a = &more.all[i];
        Apps before = { more.all, i, i };
        if (has_name(&linked, a->name) || has_target(&linked, a->target) || has_name(&before, a->name) || has_target(&before, a->target) || strpbrk(a->path, "\t\n")) continue;
        addf(&all, "%s\t%s\n", a->path, a->name);
    }
    drop_apps(&linked), drop_apps(&beside), drop_apps(&more);
    return all.data;
}

static char *far_list;
static bool far_wanted;

// Looks for apps that are not in the Start menu, in the background.
void bloodcast_look_for_apps(void) { far_wanted = true; }

// Writes them, once: lines of a path, a tab and a name. Returns the length, or 0 while there is nothing new.
uint64_t bloodcast_apps_found(uint8_t *out, size_t cap) {
    static Question q;
    if (far_wanted && !far_list && ask(&q, "", find_far_apps, 0, false, &far_list)) far_wanted = false;
    size_t n = far_list ? strlen(far_list) : 0;
    if (n > cap) return n;
    if (n) bc_give(far_list, n, out, cap);
    free(far_list);
    far_list = NULL;
    return n;
}

static IShellItem *shell_item(const char *what) {
    wchar_t *wide = is_rooted(what) || !_strnicmp(what, "shell:", 6) ? bc_wide_path(what, strlen(what)) : bc_wide(what, strlen(what));
    IShellItem *item = NULL;
    if (wide) SHCreateItemFromParsingName(wide, NULL, &IID_IShellItem, (void **)&item);
    free(wide);
    return item;
}

static bool is_store_app(const char *path) { return !_strnicmp(path, "shell:AppsFolder/", 17); }

// The name that Windows shows for an app or a file.
uint64_t bloodcast_app_name(const uint8_t *bytes, size_t len, uint8_t *out, size_t cap) {
    use_com();
    char *path = text_of(bytes, len), *name = NULL;
    wchar_t *wide = bc_wide_path(path, len);
    if (is_store_app(path)) {
        IShellItem *item = shell_item(path);
        wchar_t *shown = NULL;
        if (item && SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_NORMALDISPLAY, &shown))) name = bc_utf8(shown, NULL);
        CoTaskMemFree(shown);
        if (item) IShellItem_Release(item);
    } else if (wide && len) {
        if (!_wcsicmp(PathFindExtensionW(wide), L".exe")) name = described(wide);
        if (!name) name = shown_name(wide);
    }
    uint64_t wrote = put_text(name, out, cap);
    free(path), free(wide), free(name);
    return wrote;
}
