// What is known about a file. Part of files.c.

// --- Facts

static void add_fact(Text *all, const char *name, const char *value) {
    if (!value || !*value) return;
    addf(all, "%s%s\t", all->len ? "\n" : "", name);
    size_t from = all->len;
    add(all, value);
    one_line(all->data + from);
}

static char *facts_of(const char *path) {
    Text all = {}, where = {}, dimensions = {}, length = {}, pages = {};
    wchar_t *wide = long_path(path), *plain = bc_wide_path(path, strlen(path));
    WIN32_FILE_ATTRIBUTE_DATA is;
    if (!wide || !GetFileAttributesExW(wide, GetFileExInfoStandard, &is)) {
        free(wide), free(plain);
        add(&all, "gone\t1");
        return all.data;
    }
    bool folder = is.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
    const char *home = home_dir(), *slash = strrchr(path, '/');
    size_t n = strlen(home);
    char *parent = slash ? text_of(path, (size_t)(slash - path)) : copy_of(path), *kind_name, *size = NULL;
    if (n && is_below(parent, home, n)) addf(&where, "~%s", parent + n);
    else addf(&where, "%s%s", parent, strlen(parent) == 2 ? "/" : "");
    SHFILEINFOW kind = {};
    SHGetFileInfoW(plain, is.dwFileAttributes, &kind, sizeof kind, SHGFI_TYPENAME | SHGFI_USEFILEATTRIBUTES);
    kind_name = bc_utf8(kind.szTypeName, NULL);
    if (!folder) {
        wchar_t words[40] = L"";
        StrFormatByteSizeEx((uint64_t)is.nFileSizeHigh << 32 | is.nFileSizeLow, SFBS_FLAGS_ROUND_TO_NEAREST_DISPLAYED_DIGIT, words, 40);
        size = bc_utf8(words, NULL);
    }
    // To look into a file that OneDrive has elsewhere would fetch it.
    bool away = is.dwFileAttributes & (FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS | FILE_ATTRIBUTE_RECALL_ON_OPEN);
    IShellItem *item = folder || away ? NULL : shell_item(path);
    IShellItem2 *known = NULL;
    if (item && SUCCEEDED(IShellItem_QueryInterface(item, &IID_IShellItem2, (void **)&known))) {
        ULONG w = 0, h = 0, count = 0;
        ULONGLONG time = 0;
        if (FAILED(IShellItem2_GetUInt32(known, &PKEY_Image_HorizontalSize, &w)) || FAILED(IShellItem2_GetUInt32(known, &PKEY_Image_VerticalSize, &h))) {
            w = h = 0;
            IShellItem2_GetUInt32(known, &PKEY_Video_FrameWidth, &w), IShellItem2_GetUInt32(known, &PKEY_Video_FrameHeight, &h);
        }
        if (w && h) addf(&dimensions, "%lu × %lu", w, h);
        int s = SUCCEEDED(IShellItem2_GetUInt64(known, &PKEY_Media_Duration, &time)) ? (int)(time / 10000000) : 0;
        if (s >= 3600) addf(&length, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
        else if (s >= 1) addf(&length, "%d:%02d", s / 60, s % 60);
        if (SUCCEEDED(IShellItem2_GetUInt32(known, &PKEY_Document_PageCount, &count)) && count) addf(&pages, "%lu", count);
        IShellItem2_Release(known);
    }
    if (item) IShellItem_Release(item);
    note_opened();
    int64_t last = last_opened(path);
    char *when = last ? time_and_day(last) : NULL, *changed = time_and_day(unix_time(is.ftLastWriteTime));
    add_fact(&all, "Where", where.data);
    add_fact(&all, "Kind", kind_name);
    add_fact(&all, "Size", size);
    add_fact(&all, "Dimensions", dimensions.data);
    add_fact(&all, "Length", length.data);
    add_fact(&all, "Pages", pages.data);
    add_fact(&all, "Last opened", when);
    add_fact(&all, "Changed", changed);
    free(wide), free(plain), free(parent), free(where.data), free(kind_name), free(size), free(dimensions.data), free(length.data), free(pages.data), free(when), free(changed);
    return all.data;
}

static DWORD WINAPI read_ahead(void *unused) {
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    note_opened();
    free(facts_of(home_dir()));
    CoUninitialize();
    return 0;
}

// The first file takes longer than the others: what Windows needs for it is loaded now.
void bloodcast_facts_soon(void) { start_thread(read_ahead, NULL); }

// Lines of a name, a tab and a value about the file at `path`. Nothing while they are still to come.
uint64_t bloodcast_file_facts(const uint8_t *path, size_t len, uint8_t *out, size_t cap) {
    static Question q;
    char *about = text_of(path, len), *facts = NULL;
    uint64_t wrote = ask(&q, about, facts_of, 30, false, &facts) ? put_text(facts, out, cap) : 0;
    free(about), free(facts);
    return wrote;
}

static IEnumAssocHandlers *openers_of(const char *what, ASSOC_FILTER filter) {
    IEnumAssocHandlers *all = NULL;
    if (!is_rooted(what)) {
        wchar_t *scheme = bc_wide(what, strcspn(what, ":"));
        if (scheme) SHAssocEnumHandlersForProtocolByApplication(scheme, &IID_IEnumAssocHandlers, (void **)&all);
        free(scheme);
        return all;
    }
    wchar_t *wide = bc_wide_path(what, strlen(what));
    const wchar_t *ending = wide ? PathFindExtensionW(wide) : L"";
    if (*ending && !is_folder(wide)) SHAssocEnumHandlers(ending, filter, &all);
    free(wide);
    return all;
}

static char *list_openers(const char *what) {
    bool site = !is_rooted(what);
    wchar_t *key = need(site ? bc_wide(what, strcspn(what, ":")) : bc_wide_path(what, strlen(what))), usual[256] = L"";
    DWORD n = 256;
    const wchar_t *about = site ? key : PathFindExtensionW(key);
    if (*about) AssocQueryStringW(ASSOCF_INIT_IGNOREUNKNOWN, ASSOCSTR_FRIENDLYAPPNAME, about, NULL, usual, &n);
    Apps apps = {};
    size_t first = 0;
    IEnumAssocHandlers *all = openers_of(what, ASSOC_FILTER_RECOMMENDED);
    for (IAssocHandler *one = NULL; all && IEnumAssocHandlers_Next(all, 1, &one, NULL) == S_OK; IAssocHandler_Release(one)) {
        wchar_t *path = NULL, *shown = NULL;
        if (SUCCEEDED(IAssocHandler_GetName(one, &path)) && SUCCEEDED(IAssocHandler_GetUIName(one, &shown)) && *path && *shown) {
            char *name = bc_utf8(shown, NULL), *at = bc_utf8_path(path, NULL);
            one_line(name), one_line(at);
            if (has_name(&apps, name)) free(name), free(at);
            else {
                if (!_wcsicmp(shown, usual)) first = apps.count;
                add_app(&apps, (App){ name, at, NULL, NULL });
            }
        }
        CoTaskMemFree(path), CoTaskMemFree(shown);
    }
    if (all) IEnumAssocHandlers_Release(all);
    Text out = {};
    for (size_t i = 0; i < apps.count && i < 9; i++) {
        App *a = &apps.all[i == 0 ? first : i <= first ? i - 1 : i];
        addf(&out, "%s%s\t%s", i ? "\n" : "", a->path, a->name);
    }
    // An empty line: nothing opens it. No answer at all would mean that it is still to come.
    if (!out.len) add(&out, "\n");
    drop_apps(&apps), free(key);
    return out.data;
}

// The apps that open the file at `path`, or with `https:` a web page, the usual one first: lines of a path, a tab and a name.
uint64_t bloodcast_openers(const uint8_t *path, size_t len, uint8_t *out, size_t cap) {
    static Question file, site;
    char *about = text_of(path, len), *apps = NULL;
    uint64_t wrote = ask(is_rooted(about) ? &file : &site, about, list_openers, 30, false, &apps) ? put_text(apps, out, cap) : 0;
    free(about), free(apps);
    return wrote;
}

static bool any_far(const char *paths) {
    char *all = copy_of(paths), *rest = all;
    bool remote = false;
    for (char *one; (one = next_part(&rest, "\n"));) remote |= is_far(one);
    free(all);
    return remote;
}

static char *all_there(const char *paths) {
    char *all = copy_of(paths), *rest = all;
    bool there = true;
    for (char *one; there && (one = next_part(&rest, "\n"));) there = is_there(one);
    free(all);
    return there ? copy_of("1") : NULL;
}

// Whether the file at `path` is there: 1 yes, 2 no, 0 when a disk elsewhere has not said yet, or 3 when that takes long.
// With `why` 2 it is several, each on a line.
uint64_t bloodcast_file_ready(uint64_t why, const uint8_t *bytes, size_t len) {
    static Question q[3];
    if (why > 2 || !len) return 2;
    char *paths = text_of(bytes, len), *there = NULL;
    bool remote = any_far(paths), ready = true;
    if (remote) ready = ask(&q[why], paths, all_there, 40, true, &there);
    else there = all_there(paths);
    uint64_t is = ready ? there ? 1 : 2 : is_silent(&q[why]) ? 3 : 0;
    free(paths), free(there);
    return is;
}

static char *led_to(const char *paths) {
    Text all = {};
    char *copy = copy_of(paths), *rest = copy;
    for (char *one; (one = next_part(&rest, "\n")) && rest;) {
        // An app of the Store has no path.
        char *real = is_store_app(one) ? copy_of(one) : NULL;
        wchar_t *wide = is_rooted(one) ? long_path(one) : NULL;
        if (wide) real = final_path(wide);
        // Somebody else's file may be there and yet not be opened.
        if (wide && !real && is_there(one)) real = copy_of(one);
        add(&all, real ? real : ""), add(&all, "\n");
        free(wide), free(real);
    }
    free(copy);
    return all.data;
}

// Where each path leads in truth: an empty line for one that leads to nothing. All stay as they are when a disk among them does not
// answer. Writes nothing while that is not known yet. Every line ends with a line feed, here and in `paths`.
uint64_t bloodcast_real_paths(const uint8_t *bytes, size_t len, uint8_t *out, size_t cap) {
    static Question q;
    char *paths = text_of(bytes, len), *real = NULL;
    bool remote = any_far(paths), ready = true;
    if (remote) ready = ask(&q, paths, led_to, 300, true, &real);
    else real = led_to(paths);
    uint64_t wrote = ready ? put_text(real, out, cap) : is_silent(&q) ? put_text(paths, out, cap) : 0;
    free(paths), free(real);
    return wrote;
}
