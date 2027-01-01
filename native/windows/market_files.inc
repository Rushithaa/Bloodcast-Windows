// How market.h keeps its files on Windows. Two folders can't trade places in one step there: the old one goes aside first, as
// `.before-`, and `market_sweep` puts it back if the computer stopped in between.

static void *market_file(const char *root, const char *path, size_t limit, size_t *size, time_t *when) {
    if (!market_path(path)) return NULL;
    wchar_t *folder = disk_path(root);
    void *data = folder ? disk_read(disk_open_below(folder, path), limit, size, when) : NULL;
    free(folder);
    return data;
}

static bool market_write(const wchar_t *folder, const char *name, const void *bytes, size_t size) {
    wchar_t *path = disk_within(folder, name);
    bool ok = path && disk_write(path, bytes, size);
    free(path);
    return ok;
}

// The names that Windows keeps for devices.
static bool market_device(const char *name) {
    static const char *const all[] = { "con", "prn", "aux", "nul" };
    for (int i = 0; i < 4; i++) if (!strcmp(name, all[i])) return true;
    return strlen(name) == 4 && (!strncmp(name, "com", 3) || !strncmp(name, "lpt", 3)) && name[3] >= '0' && name[3] <= '9';
}

static void *market_part(const wchar_t *folder, const char *name, size_t limit, size_t *size) { return disk_read(disk_open_below(folder, name), limit, size, NULL); }

// See the same in market.h.
static bool market_unchanged(const wchar_t *old) {
    size_t size = 0, n = 0;
    char hex[65];
    void *program = market_part(old, "run", MARKET_RUN, &size);
    if (!program) program = market_part(old, "recipe.txt", MARKET_RUN, &size);
    void *noted = market_part(old, ".market", 64, &n);
    bool same = program && noted && n == 64 && market_digest(program, size, hex) && !memcmp(noted, hex, 64);
    free(program);
    free(noted);
    return same;
}

// Never discard an unexpected file in a hand-made extension. An update can replace only what we ship.
static bool market_managed(const wchar_t *old, const wchar_t *stage, bool *kept) {
    wchar_t *all = disk_under(old, L"*");
    WIN32_FIND_DATAW e;
    HANDLE look = all ? FindFirstFileW(all, &e) : INVALID_HANDLE_VALUE;
    free(all);
    if (look == INVALID_HANDLE_VALUE) return false;
    int files = 0;
    bool ok = true, more = true;
    for (; ok && more; more = ok && FindNextFileW(look, &e)) {
        const wchar_t *name = e.cFileName;
        if (!wcscmp(name, L".") || !wcscmp(name, L"..")) continue;
        bool folder = e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
        if (e.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ok = false;
        else if (folder && !_wcsicmp(name, L"kept")) *kept = true;
        else if (folder) ok = false;
        else if (!_wcsicmp(name, L"run") || !_wcsicmp(name, L"recipe.txt") || !_wcsicmp(name, L"about.txt")) files++;
        else if (!_wcsicmp(name, L"settings.txt") || !_wcsicmp(name, L"used.txt") || !_wcsicmp(name, L"desktop.ini")) {
            // The same file, with the original name intact until the swap succeeds. Not every disk can give it a second name.
            wchar_t *from = disk_under(old, name), *to = disk_under(stage, name);
            ok = from && to && (CreateHardLinkW(to, from, NULL) || CopyFileW(from, to, TRUE));
            free(from), free(to);
        } else if (_wcsicmp(name, L"license.txt") && _wcsicmp(name, L".market")) ok = false;
    }
    if (ok && GetLastError() != ERROR_NO_MORE_FILES) ok = false;
    FindClose(look);
    return ok && files == 2 && market_unchanged(old);
}

// Take away what we put into a staging folder, and the folder once it is empty. Never recurse into kept.
static void market_clear(const wchar_t *folder) {
    if (!disk_folder(folder)) return;
    static const wchar_t *const ours[] = { L"run", L"recipe.txt", L"about.txt", L"license.txt", L"settings.txt", L"used.txt", L".market", L"desktop.ini" };
    for (unsigned i = 0; i < sizeof ours / sizeof *ours; i++) {
        wchar_t *path = disk_under(folder, ours[i]);
        if (path) DeleteFileW(path);
        free(path);
    }
    wchar_t *kept = disk_under(folder, L"kept");
    if (kept) RemoveDirectoryW(kept);
    free(kept);
    RemoveDirectoryW(folder);
}

static bool market_publish(const wchar_t *dir, const wchar_t *stage, const char *id, bool update) {
    char aside[MARKET_NAME], task[80];
    snprintf(task, sizeof task, "before-%s", id);
    wchar_t *place = disk_within(dir, id), *kept_new = disk_under(stage, L"kept"), *kept_old = place ? disk_under(place, L"kept") : NULL;
    wchar_t *before = market_temp(aside, task) ? disk_within(dir, aside) : NULL;
    bool ok = false, kept = false;
    if (!place || !kept_new || !kept_old || !before) goto done;
    if (update && (!disk_folder(place) || !market_managed(place, stage, &kept))) goto done;
    if (kept ? !disk_move(kept_old, kept_new, false) : !CreateDirectoryW(kept_new, NULL)) goto done;
    if (!update) ok = disk_move(stage, place, false);
    else if (disk_move(place, before, false)) {
        ok = disk_move(stage, place, false);
        if (ok) market_clear(before);
        else disk_move(before, place, false);
    }
    if (!ok && kept) disk_move(kept_new, kept_old, false);
done:
    free(place), free(kept_new), free(kept_old), free(before);
    return ok;
}

// The ID in the name `temp` of a folder that `market_temp` made for `task`, or false.
static bool market_meant(const char *temp, const char *task, char id[MARKET_NAME]) {
    size_t n = strlen(temp), skip = strlen(task);
    if (n <= skip + MARKET_SALT || n >= MARKET_NAME || strncmp(temp, task, skip)) return false;
    snprintf(id, MARKET_NAME, "%.*s", (int)(n - skip - MARKET_SALT), temp + skip);
    return id[0] != '-' && !id[strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789-")];
}

static void market_mend(const wchar_t *stage, const wchar_t *place, bool whole) {
    wchar_t *from = disk_under(stage, L"kept"), *to = disk_under(place, L"kept");
    if (from && to) {
        if (whole && disk_none(place)) disk_move(stage, place, false);
        // Only takes the place of a missing or an empty one. Without the extension, or beside newer files, the saved ones stay where they are.
        if (disk_folder(from) && !RemoveDirectoryW(from) && disk_folder(place) && (disk_none(to) || RemoveDirectoryW(to))) disk_move(from, to, false);
        if (disk_none(from)) market_clear(stage);
    }
    free(from), free(to);
}

// What an install or an update left behind when the computer stopped in the middle of it. What another Bloodcast just began is left alone.
static void market_sweep(const char *base) {
    wchar_t *home = disk_path(base), *dir = home ? disk_under(home, L"extensions") : NULL;
    for (int after = 0; dir && disk_folder(dir) && after < 2; after++) {
        wchar_t *all = disk_under(dir, after ? L".install-*" : L".before-*");
        WIN32_FIND_DATAW e;
        HANDLE look = all ? FindFirstFileW(all, &e) : INVALID_HANDLE_VALUE;
        free(all);
        if (look == INVALID_HANDLE_VALUE) continue;
        FILETIME t;
        GetSystemTimeAsFileTime(&t);
        uint64_t now = (uint64_t)t.dwHighDateTime << 32 | t.dwLowDateTime;
        do {
            uint64_t at = (uint64_t)e.ftLastWriteTime.dwHighDateTime << 32 | e.ftLastWriteTime.dwLowDateTime;
            if (!(e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (e.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || now < at + 600000000ull) continue;
            char *name = bc_utf8(e.cFileName, NULL), id[MARKET_NAME];
            bool ours = name && market_meant(name, after ? ".install-" : ".before-", id);
            wchar_t *stage = ours ? disk_within(dir, name) : NULL, *place = ours ? disk_within(dir, id) : NULL;
            if (stage && place) market_mend(stage, place, !after);
            free(name), free(stage), free(place);
        } while (FindNextFileW(look, &e));
        FindClose(look);
    }
    free(dir), free(home);
}

static bool market_put(MarketJob *j) {
    char hex[65], temp[MARKET_NAME], task[80];
    if (!j->data || j->size != j->expected || !market_digest(j->data, j->size, hex) || strcmp(hex, j->sha)) { j->failed = MARKET_DAMAGED; return false; }
    if (market_device(j->id)) return false;
    wchar_t *home = disk_path(j->home), *dir = home ? disk_under(home, L"extensions") : NULL, *place = dir ? disk_within(dir, j->id) : NULL, *stage = NULL;
    bool ok = false;
    if (!place) goto done;
    CreateDirectoryW(dir, NULL);
    if (!disk_folder(dir)) goto done;
    if (!j->update && disk_none(place)) {
        // What an earlier one of this name was told in secret is not for this one. It stays, under a name that none can have.
        char told[80], before[80];
        snprintf(told, sizeof told, "secrets/%s.txt", j->id);
        snprintf(before, sizeof before, "secrets/%s.before.txt", j->id);
        wchar_t *from = disk_within(home, told), *to = disk_within(home, before);
        bool gone = from && to && (disk_none(from) || disk_move(from, to, true));
        free(from), free(to);
        if (!gone) goto done;
    }
    snprintf(task, sizeof task, "install-%s", j->id);
    if (!market_temp(temp, task) || !(stage = disk_within(dir, temp)) || !CreateDirectoryW(stage, NULL)) goto done;
    // One that is only a recipe is run by Bloodcast's own program, on every system.
    const char *file = strrchr(j->path, '/');
    bool recipe = file && !strcmp(file, "/recipe.txt");
    ok = market_write(stage, recipe ? "recipe.txt" : "run", j->data, j->size) &&
         market_write(stage, "about.txt", j->about, strlen(j->about)) &&
         market_write(stage, "license.txt", j->license, strlen(j->license)) &&
         market_write(stage, ".market", hex, 64) &&
         market_publish(dir, stage, j->id, j->update);
    if (!ok) market_clear(stage);
done:
    free(home), free(dir), free(place), free(stage);
    return ok;
}

static void market_cache_write(const char *folder, const char *name, const MarketJob *j) {
    char temp[MARKET_NAME];
    wchar_t *dir = disk_path(folder), *from = NULL, *to = NULL;
    if (dir) CreateDirectoryW(dir, NULL);
    if (dir && disk_folder(dir) && market_temp(temp, "list") && (from = disk_within(dir, temp)) && (to = disk_within(dir, name)) && disk_write(from, j->data, j->size) && !disk_move(from, to, true)) DeleteFileW(from);
    free(dir), free(from), free(to);
}

extern uint64_t bloodcast_trash(const uint8_t *path, size_t length);

// An extension and its private file go in one trip. That file is never in the extension's readable folder, even during rollback.
static bool market_bundle(const char *base, const wchar_t *home, const wchar_t *program, const wchar_t *secret, const char *id, const char *file) {
    char temp[MARKET_NAME];
    if (!market_temp(temp, "remove")) return false;
    size_t cap = strlen(base) + strlen(temp) + strlen(id) + 3;
    char *path = malloc(cap);
    wchar_t *parent = disk_within(home, temp), *dir = parent ? disk_within(parent, id) : NULL;
    wchar_t *programs = dir ? disk_under(dir, L"extensions") : NULL, *secrets = dir ? disk_under(dir, L"secrets") : NULL;
    wchar_t *to = programs ? disk_within(programs, id) : NULL, *told = secrets ? disk_within(secrets, file) : NULL;
    bool moved = false;
    if (path && to && told && CreateDirectoryW(parent, NULL)) {
        snprintf(path, cap, "%s/%s/%s", base, temp, id);
        // Restore the bundle by putting its two subfolders back into the configuration folder.
        if (CreateDirectoryW(dir, NULL) && CreateDirectoryW(programs, NULL) && CreateDirectoryW(secrets, NULL) && disk_move(program, to, false)) {
            if (disk_move(secret, told, false)) {
                moved = bloodcast_trash((const uint8_t *)path, strlen(path)) == 1;
                if (!moved) disk_move(told, secret, false);
            }
            if (!moved) disk_move(to, program, false);
        }
        if (!moved) RemoveDirectoryW(secrets), RemoveDirectoryW(programs), RemoveDirectoryW(dir);
        RemoveDirectoryW(parent);
    }
    free(path), free(parent), free(dir), free(programs), free(secrets), free(to), free(told);
    return moved;
}

uint64_t bloodcast_market_trash(const uint8_t *folder, size_t length, const uint8_t *name, size_t n) {
    if (!length || length >= 4096 || !n || n > 60) return 0;
    char base[4096], id[61], file[65], path[4200];
    memcpy(base, folder, length);
    base[length] = 0;
    memcpy(id, name, n);
    id[n] = 0;
    if (id[0] == '-' || strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789-") != n || market_device(id)) return 0;
    snprintf(file, sizeof file, "%s.txt", id);
    snprintf(path, sizeof path, "%s/extensions/%s", base, id);
    wchar_t *home = disk_path(base), *extensions = home ? disk_under(home, L"extensions") : NULL, *secrets = home ? disk_under(home, L"secrets") : NULL;
    wchar_t *program = extensions ? disk_within(extensions, id) : NULL, *secret = secrets ? disk_within(secrets, file) : NULL;
    bool ok = false;
    if (program && secret && disk_folder(extensions) && !disk_none(program)) {
        if (disk_none(secret)) ok = bloodcast_trash((const uint8_t *)path, strlen(path)) == 1;
        else {
            DWORD is = GetFileAttributesW(secret);
            if (disk_folder(secrets) && is != INVALID_FILE_ATTRIBUTES && !(is & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) ok = market_bundle(base, home, program, secret, id, file);
        }
    }
    free(home), free(extensions), free(secrets), free(program), free(secret);
    return ok;
}
