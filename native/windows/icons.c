// Icons of apps and files, pictures in files, emoji, and the look of the desktop: its colors, its background, and pictures of our windows.
#include "host.h"
#include "drawing.inc"

// What `bloodcast_draw_icon` says of an icon that is still being made.
#define LATER UINT64_MAX

// --- A window that nobody sees. It hears what the system tells all windows, and a message to it turns the loop.

enum { MADE = WM_APP + 1, ICONS_CHANGED };
static HWND g_ears;
static bool g_colors_known;
static void show_look(void);

// The icons of files have to be drawn anew, and who has asked already.
static unsigned g_turn;

static LRESULT CALLBACK hear(HWND window, UINT what, WPARAM w, LPARAM l) {
    switch (what) {
        case MADE: show_look(); return 0;
        case ICONS_CHANGED: g_turn++; return 0;
        case WM_SETTINGCHANGE: case WM_SYSCOLORCHANGE: case WM_THEMECHANGED: case WM_DWMCOLORIZATIONCOLORCHANGED: g_colors_known = false; break;
        default: break;
    }
    return DefWindowProcW(window, what, w, l);
}

static void listen(void) {
    if (g_ears) return;
    const WNDCLASSEXW kind = { .cbSize = sizeof kind, .lpfnWndProc = hear, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"BloodcastLooks" };
    RegisterClassExW(&kind);
    // Not one for messages only: those are not told of a new look.
    g_ears = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kind.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, NULL, NULL, kind.hInstance, NULL);
    PIDLIST_ABSOLUTE all = NULL;
    if (g_ears && SUCCEEDED(SHGetKnownFolderIDList(&FOLDERID_Desktop, 0, NULL, &all))) {
        const SHChangeNotifyEntry of = { (PCIDLIST_ABSOLUTE)all, TRUE };
        SHChangeNotifyRegister(g_ears, SHCNRF_ShellLevel, SHCNE_ASSOCCHANGED, ICONS_CHANGED, 1, &of);
        ILFree(all);
    }
}

static void wake(void) { if (g_ears) PostMessageW(g_ears, MADE, 0, 0); }

// --- What is made on other threads, from when it is asked for until it is fetched

typedef enum { FOR_ICONS, FOR_PICTURES, FOR_SITES, LANES } Lane;
typedef enum { ICON, THUMB, OPEN, LOOK } Kind;
typedef struct Job {
    struct Job *next;
    Kind kind;
    Lane lane;
    Box box;
    uint32_t ink;
    char *key, *name;
    uint8_t *bytes, *rgba; // NULL as well when there is no picture
    size_t len;
    bool begun, done, gone;
} Job;

static SRWLOCK g_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE g_work = CONDITION_VARIABLE_INIT, g_done = CONDITION_VARIABLE_INIT;
static Job *g_jobs;
// How many threads each lane has, and how many of them wait for work.
static int g_threads[LANES], g_idle[LANES];
// The system takes long for an icon now, so nobody waits for one.
static bool g_slow;

static void free_job(Job *j) { free(j->key), free(j->name), free(j->bytes), free(j->rgba), free(j); }

// With the lock held: lets go of a job, which is freed by its thread while that is at it.
static void let_go(Job *gone) {
    for (Job **j = &g_jobs; *j; j = &(*j)->next) {
        if (*j != gone) continue;
        *j = gone->next;
        if (gone->begun && !gone->done) gone->gone = true; else free_job(gone);
        return;
    }
}

static const uint8_t k_logo[] = {
#embed "../../assets/icon.png"
};

#define APPS "shell:AppsFolder/"

// A path of Blood as the shell reads it. The name of an app can be an address, and keeps its `/`.
static wchar_t *shell_path(const char *name) {
    if (!strncmp(name, "ms-settings:", 12)) name = APPS "windows.immersivecontrolpanel_cw5n1h2txyewy!microsoft.windows.immersivecontrolpanel";
    const size_t apps = sizeof APPS - 1;
    wchar_t *out = strncmp(name, APPS, apps) || !strstr(name, "://") ? bc_wide_path(name, strlen(name)) : bc_wide(name, strlen(name));
    if (out && !strncmp(name, APPS, apps)) out[apps - 1] = L'\\';
    return out;
}

static uint8_t *read_all(HANDLE file, size_t most, size_t *len) {
    LARGE_INTEGER size = {};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || (uint64_t)size.QuadPart > most) return NULL;
    uint8_t *out = malloc((size_t)size.QuadPart);
    DWORD got = 0;
    for (*len = 0; out && *len < (size_t)size.QuadPart; *len += got) if (!ReadFile(file, out + *len, (DWORD)min((size_t)size.QuadPart - *len, 1u << 20), &got, NULL) || !got) break;
    if (*len == (size_t)size.QuadPart) return out;
    free(out);
    return NULL;
}

// Opens a picture that an extension keeps: a folder, a line feed and what is in it. Each folder on the way is held, so that it can't be
// replaced while this looks, and none of them may be a link to elsewhere.
static HANDLE open_kept(const char *name) {
    const char *split = strchr(name, '\n');
    if (!split || !split[1] || strpbrk(split + 1, "\\:*?\"<>|\n") || split - name < 3 || name[1] != ':') return INVALID_HANDLE_VALUE;
    HANDLE held[16], file = INVALID_HANDLE_VALUE;
    size_t count = 0;
    bool ok = true;
    for (const char *at = split; ok && at; at = strchr(at + 1, '/')) {
        const char *part = at + 1, *stop = strchr(part, '/');
        const size_t size = stop ? (size_t)(stop - part) : strlen(part);
        // Windows leaves out dots and blanks at the end, and they would lead up.
        if (!size || strchr(". ", part[size - 1]) || count == sizeof held / sizeof *held) { ok = false; break; }
        char *to = _strdup(name);
        to[split - name] = '/', to[at - name] = 0;
        wchar_t *path = bc_wide_path(to, strlen(to));
        free(to);
        HANDLE dir = path ? CreateFileW(path, FILE_READ_ATTRIBUTES | FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL) : INVALID_HANDLE_VALUE;
        free(path);
        BY_HANDLE_FILE_INFORMATION is;
        if (dir == INVALID_HANDLE_VALUE) { ok = false; break; }
        held[count++] = dir;
        ok = GetFileInformationByHandle(dir, &is) && (is.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(is.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT);
    }
    if (ok) {
        char *to = _strdup(name);
        to[split - name] = '/';
        wchar_t *path = bc_wide_path(to, strlen(to));
        free(to);
        BY_HANDLE_FILE_INFORMATION is;
        if (path) file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        free(path);
        if (file != INVALID_HANDLE_VALUE && (GetFileType(file) != FILE_TYPE_DISK || !GetFileInformationByHandle(file, &is) || is.nNumberOfLinks != 1
            || (is.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))) CloseHandle(file), file = INVALID_HANDLE_VALUE;
    }
    while (count) CloseHandle(held[--count]);
    return file;
}

#define PICTURE_LIMIT (4u << 20)
enum { MOST_MOVES = 5 };

// Asks for one address. Returns the answer, or NULL with where to go on in `next` when it was moved within the site.
static uint8_t *ask_site(HINTERNET net, const wchar_t *url, size_t *len, wchar_t **next) {
    wchar_t host[256], *path = NULL, to[2100];
    URL_COMPONENTSW is = { .dwStructSize = sizeof is, .lpszHostName = host, .dwHostNameLength = 256, .dwUrlPathLength = 1, .dwExtraInfoLength = 1, .dwUserNameLength = 1, .dwPasswordLength = 1 };
    if (!WinHttpCrackUrl(url, 0, 0, &is) || is.nScheme != INTERNET_SCHEME_HTTPS || is.nPort != 443 || !*host || is.dwUserNameLength || is.dwPasswordLength) return NULL;
    // A `#` and what is behind it is not for the site.
    path = _wcsdup(is.lpszUrlPath ? is.lpszUrlPath : L"/");
    if (path) path[wcscspn(path, L"#")] = 0;
    static const wchar_t *kinds[] = { L"image/*", L"*/*;q=0.5", NULL };
    HINTERNET site = path ? WinHttpConnect(net, host, 443, 0) : NULL;
    HINTERNET ask = site ? WinHttpOpenRequest(site, L"GET", *path ? path : L"/", NULL, WINHTTP_NO_REFERER, kinds, WINHTTP_FLAG_SECURE) : NULL;
    DWORD off = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION, code = 0, size = sizeof code;
    uint8_t *out = NULL;
    *len = 0;
    if (ask && WinHttpSetOption(ask, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off) && WinHttpSendRequest(ask, WINHTTP_NO_ADDITIONAL_HEADERS, 0, NULL, 0, 0, 0) && WinHttpReceiveResponse(ask, NULL)
        && WinHttpQueryHeaders(ask, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &code, &size, NULL)) {
        if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
            size = sizeof to;
            wchar_t whole[2100], other[256];
            DWORD room = 2100;
            URL_COMPONENTSW moved = { .dwStructSize = sizeof moved, .lpszHostName = other, .dwHostNameLength = 256 };
            if (WinHttpQueryHeaders(ask, WINHTTP_QUERY_LOCATION, NULL, to, &size, NULL) && SUCCEEDED(UrlCombineW(url, to, whole, &room, 0)) && WinHttpCrackUrl(whole, 0, 0, &moved)
                && moved.nScheme == INTERNET_SCHEME_HTTPS && moved.nPort == 443 && !_wcsicmp(host, other)) *next = _wcsdup(whole);
        } else if (code >= 200 && code < 300 && (out = malloc(PICTURE_LIMIT + 1))) {
            const ULONGLONG until = GetTickCount64() + 20000;
            DWORD got = 0;
            bool whole = false;
            while (GetTickCount64() < until && WinHttpReadData(ask, out + *len, (DWORD)(PICTURE_LIMIT + 1 - *len), &got)) {
                if (!got) { whole = *len > 0; break; }
                if ((*len += got) > PICTURE_LIMIT) break;
            }
            if (!whole) free(out), out = NULL;
        }
    }
    if (ask) WinHttpCloseHandle(ask);
    if (site) WinHttpCloseHandle(site);
    free(path);
    return out;
}

static uint8_t *from_site(const char *name, size_t *len) {
    wchar_t *url = bc_wide(name, strlen(name));
    HINTERNET net = url ? WinHttpOpen(L"Bloodcast", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0) : NULL;
    uint8_t *out = NULL;
    if (net) WinHttpSetTimeouts(net, 8000, 8000, 8000, 10000);
    for (int i = 0; net && url && !out && i <= MOST_MOVES; i++) {
        wchar_t *next = NULL;
        out = ask_site(net, url, len, &next);
        free(url);
        url = next;
    }
    free(url);
    if (net) WinHttpCloseHandle(net);
    return out;
}

static uint8_t *read_file(const wchar_t *path, size_t most, size_t *len) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    uint8_t *out = file == INVALID_HANDLE_VALUE ? NULL : read_all(file, most, len);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    return out;
}

// The picture of a file, never its icon.
static bool draw_thumb(const Box *b, const char *name, uint8_t *out, uint32_t *w, uint32_t *h) {
    wchar_t *path = shell_path(name);
    const DWORD is = path ? GetFileAttributesW(path) : INVALID_FILE_ATTRIBUTES;
    const size_t n = strlen(name);
    bool ok = false;
    // One that lies only in the cloud would be fetched for it.
    if (is != INVALID_FILE_ATTRIBUTES && !(is & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS))) {
        ok = draw_shell(path, false, b, out, w, h);
        if (!ok && n > 4 && !_stricmp(name + n - 4, ".svg")) {
            size_t len = 0;
            uint8_t *bytes = read_file(path, 1 << 20, &len);
            ok = bytes && is_drawing(bytes, len) && draw_svg(b, bytes, len, 0, out, w, h);
            free(bytes);
        }
    }
    free(path);
    return ok;
}

static bool make(const Job *j, uint8_t *out) {
    uint32_t w = 0, h = 0;
    bool ok = false;
    if (j->bytes) ok = draw_picture(NULL, j->bytes, j->len, 120e6, &j->box, out, &w, &h);
    else if (j->kind == OPEN) {
        size_t len = 0;
        uint8_t *bytes = NULL;
        if (j->lane == FOR_SITES) bytes = from_site(j->name, &len);
        else {
            HANDLE file = open_kept(j->name);
            if (file != INVALID_HANDLE_VALUE) bytes = read_all(file, PICTURE_LIMIT, &len), CloseHandle(file);
        }
        ok = bytes && draw_open(&j->box, bytes, len, j->ink, out, &w, &h);
        free(bytes);
    } else if (j->kind == ICON && !*j->name) ok = draw_picture(NULL, k_logo, sizeof k_logo, 120e6, &j->box, out, &w, &h);
    else {
        if (j->kind != ICON) ok = draw_thumb(&j->box, j->name, out, &w, &h);
        if (!ok && j->kind != THUMB) {
            wchar_t *path = shell_path(j->name);
            Box b = j->box;
            if (j->kind == LOOK) b.grow = 1;
            ok = path && draw_shell(path, true, &b, out, &w, &h);
            free(path);
        }
    }
    if (ok && w && h) round_corners(&j->box, w, h, out);
    return ok;
}

static unsigned __stdcall work(void *of) {
    const Lane lane = (Lane)(intptr_t)of;
    begin_com();
    AcquireSRWLockExclusive(&g_lock);
    for (;;) {
        // The oldest is the last.
        Job *mine = NULL;
        for (Job *j = g_jobs; j; j = j->next) if (j->lane == lane && !j->begun) mine = j;
        if (!mine) {
            g_idle[lane]++;
            const bool more = SleepConditionVariableSRW(&g_work, &g_lock, 10000, 0);
            g_idle[lane]--;
            if (more) continue;
            // It may have come at the last moment.
            bool any = false;
            for (Job *j = g_jobs; j; j = j->next) any |= j->lane == lane && !j->begun;
            if (any) continue;
            break;
        }
        mine->begun = true;
        ReleaseSRWLockExclusive(&g_lock);
        const ULONGLONG from = GetTickCount64();
        uint8_t *rgba = calloc(1, room_of(&mine->box));
        if (rgba && !make(mine, rgba)) free(rgba), rgba = NULL;
        AcquireSRWLockExclusive(&g_lock);
        mine->rgba = rgba, mine->done = true;
        if (lane == FOR_ICONS) g_slow = GetTickCount64() - from > 60;
        if (mine->gone) free_job(mine);
        WakeAllConditionVariable(&g_done);
        wake();
    }
    g_threads[lane]--;
    ReleaseSRWLockExclusive(&g_lock);
    CoUninitialize();
    return 0;
}

// With the lock held.
static Job *job_of(const char *key) {
    for (Job *j = g_jobs; j; j = j->next) if (!strcmp(j->key, key)) return j;
    return NULL;
}

static Job *begin_job(const char *key, Kind kind, Lane lane, Box box, const char *name, const uint8_t *bytes, size_t len) {
    static const int most[LANES] = { 4, 2, 2 };
    // Those that scrolled away before they were done are nobody's any more.
    size_t count = 0, waits = 0;
    for (Job *j = g_jobs; j; j = j->next) count += j->done && j->kind != LOOK;
    for (Job *j = g_jobs, *next; j && count > 100; j = next) {
        next = j->next;
        if (j->done && j->kind != LOOK) let_go(j), count--;
    }
    Job *j = calloc(1, sizeof *j);
    if (!j) abort();
    *j = (Job){ .next = g_jobs, .kind = kind, .lane = lane, .box = box, .key = _strdup(key), .name = _strdup(name), .len = len };
    if (bytes && (j->bytes = malloc(len))) memcpy(j->bytes, bytes, len);
    if (!j->key || !j->name || (bytes && !j->bytes)) abort();
    g_jobs = j;
    for (Job *o = g_jobs; o; o = o->next) waits += o->lane == lane && !o->begun;
    if (waits > (size_t)g_idle[lane] && g_threads[lane] < most[lane]) {
        const uintptr_t thread = _beginthreadex(NULL, 0, work, (void *)(intptr_t)lane, 0, NULL);
        if (thread) g_threads[lane]++, CloseHandle((HANDLE)thread);
    }
    WakeAllConditionVariable(&g_work);
    return j;
}

static char *text_of(const uint8_t *bytes, size_t len) {
    char *out = calloc(len + 1, 1);
    if (!out) abort();
    if (len) memcpy(out, bytes, len);
    return out;
}

// --- Icons

static char *icon_key(size_t side, const char *name) {
    char *key = malloc(strlen(name) + 32);
    if (!key) abort();
    snprintf(key, strlen(name) + 32, "icon %zu %s", side, name);
    return key;
}

static Box icon_box(size_t side) { return (Box){ .w = (uint32_t)side, .h = (uint32_t)side, .grow = 1e6f, .scale = 1 }; }

static uint64_t file_icon(const char *name, size_t side, uint64_t wait, uint8_t *out) {
    char *key = icon_key(side, name);
    AcquireSRWLockExclusive(&g_lock);
    Job *j = job_of(key);
    if (!j) j = begin_job(key, ICON, FOR_ICONS, icon_box(side), name, NULL, 0);
    free(key);
    const ULONGLONG until = GetTickCount64() + (g_slow ? 0 : wait);
    for (ULONGLONG now; !j->done && (now = GetTickCount64()) < until;) SleepConditionVariableSRW(&g_done, &g_lock, (DWORD)(until - now), 0);
    if (!j->done) {
        if (wait) g_slow = true;
        ReleaseSRWLockExclusive(&g_lock);
        return LATER;
    }
    const bool ok = j->rgba;
    if (ok) memcpy(out, j->rgba, side * side * 4);
    let_go(j);
    ReleaseSRWLockExclusive(&g_lock);
    return ok || bloodcast_glyph("info", (float)side * 0.6f, 1, 0x88888E, side, false, out) ? side : 0;
}

// Draws an icon into a square of `box` points at `scale`, as straight-alpha sRGB RGBA, and returns its side in pixels, 0 when there is
// none, or all ones while it is being made. Kind 0 is that of the file at `name`, for which it waits up to `wait` ms, or our own without
// a name; kind 1 one of our signs at `pt` points in the color `ink`, and kind 2 the emoji `name`, both with ON_TILE on a tile.
uint64_t bloodcast_draw_icon(uint64_t kind, uint64_t wait, float box, float pt, float scale, uint32_t ink, const uint8_t *name, size_t len, uint8_t *out, size_t cap) {
    listen();
    const float pixels = box * scale;
    if (!(pixels >= 0.5f) || pixels > 4096) return 0;
    const size_t side = (size_t)lroundf(pixels);
    if (side * side * 4 > cap) return 0;
    memset(out, 0, side * side * 4);
    uint64_t is = 0;
    if (kind & 2) {
        wchar_t *text = bc_wide(name, len);
        if (text && draw_emoji(text, pt * scale, (uint32_t)side, out)) is = side;
        if (is && kind & ON_TILE) put_on_tile(out, side, scale, is_dark_ink(ink));
        free(text);
        return is;
    }
    char *called = text_of(name, len);
    is = kind & 1 ? (bloodcast_glyph(called, pt, scale, ink, side, kind & ON_TILE, out) ? side : 0) : file_icon(called, side, wait, out);
    free(called);
    return is;
}

// Has an icon made that is going to be asked for, so that none waits for the one before.
void bloodcast_icon_ahead(float box, float scale, const uint8_t *name, size_t len) {
    listen();
    const float pixels = box * scale;
    if (!(pixels >= 0.5f) || pixels > 4096) return;
    const size_t side = (size_t)lroundf(pixels);
    char *called = text_of(name, len), *key = icon_key(side, called);
    AcquireSRWLockExclusive(&g_lock);
    if (!job_of(key)) begin_job(key, ICON, FOR_ICONS, icon_box(side), called, NULL, 0);
    ReleaseSRWLockExclusive(&g_lock);
    free(key), free(called);
}

// The palette is gone, and with it the rows that were waiting.
void bloodcast_forget_icons(void) {
    AcquireSRWLockExclusive(&g_lock);
    for (Job *j = g_jobs, *next; j; j = next) {
        next = j->next;
        if (j->kind == ICON) let_go(j);
    }
    ReleaseSRWLockExclusive(&g_lock);
}

// The shell says itself when its icons change, see `hear`.
void bloodcast_check_icons(void) { listen(); }

// Whether the icons of files have to be drawn anew, once.
uint64_t bloodcast_icons_outdated(void) {
    static unsigned drawn;
    const bool was = drawn != g_turn;
    drawn = g_turn;
    return was;
}

// --- Icons kept from the last time, one file for each, so that the palette opens complete

enum { MOST_KEPT = 3000 };
#define WEEK (7ull * 24 * 3600 * 10000000)

static uint64_t mix(uint64_t h, const void *bytes, size_t len) {
    for (size_t i = 0; i < len; i++) h = (h ^ ((const uint8_t *)bytes)[i]) * 0x100000001B3u;
    return h ^ h >> 29;
}

static uint64_t as_number(FILETIME t) { return (uint64_t)t.dwHighDateTime << 32 | t.dwLowDateTime; }

static uint64_t mix_file(uint64_t h, const wchar_t *path) {
    WIN32_FILE_ATTRIBUTE_DATA f;
    if (!path || !GetFileAttributesExW(path, GetFileExInfoStandard, &f)) return mix(h, "", 1);
    const uint64_t is[] = { as_number(f.ftLastWriteTime), (uint64_t)f.nFileSizeHigh << 32 | f.nFileSizeLow };
    return mix(h, is, sizeof is);
}

static bool is_old(const WIN32_FILE_ATTRIBUTE_DATA *f) {
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    return as_number(now) < as_number(f->ftLastWriteTime) || as_number(now) - as_number(f->ftLastWriteTime) > WEEK;
}

// The folder they are in, or NULL when nothing is kept: a check leaves no traces.
static const wchar_t *kept_folder(void) {
    static wchar_t folder[MAX_PATH];
    static bool tried;
    if (tried) return *folder ? folder : NULL;
    tried = true;
    wchar_t home[MAX_PATH], all[MAX_PATH + 4];
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", home, MAX_PATH);
    if (GetEnvironmentVariableW(L"BLOODCAST_VERIFY_DIR", NULL, 0) || !n || n > MAX_PATH - 64) return NULL;
    swprintf(folder, MAX_PATH, L"%ls\\Bloodcast", home);
    CreateDirectoryW(folder, NULL);
    wcscat(folder, L"\\icons");
    CreateDirectoryW(folder, NULL);
    // Those of apps that are gone, and of other sizes.
    WIN32_FIND_DATAW one;
    size_t count = 0;
    swprintf(all, MAX_PATH + 4, L"%ls\\*", folder);
    HANDLE each = FindFirstFileW(all, &one);
    for (BOOL more = each != INVALID_HANDLE_VALUE; more; more = FindNextFileW(each, &one)) {
        const WIN32_FILE_ATTRIBUTE_DATA f = { .ftLastWriteTime = one.ftLastWriteTime };
        if (one.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || (++count <= MOST_KEPT && !is_old(&f))) continue;
        wchar_t path[MAX_PATH * 2];
        swprintf(path, MAX_PATH * 2, L"%ls\\%ls", folder, one.cFileName);
        DeleteFileW(path);
    }
    if (each != INVALID_HANDLE_VALUE) FindClose(each);
    return folder;
}

// Where the icon is kept that `how` and `name` stand for, by this Bloodcast and for the file as it is now.
static bool kept_path(const uint8_t *how, size_t how_len, const uint8_t *name, size_t name_len, wchar_t out[MAX_PATH]) {
    static uint64_t by;
    const wchar_t *folder = kept_folder();
    if (!folder) return false;
    if (!by) {
        wchar_t self[MAX_PATH] = L"";
        GetModuleFileNameW(NULL, self, MAX_PATH);
        by = mix_file(0xCBF29CE484222325u, self);
    }
    uint64_t h[2];
    for (int i = 0; i < 2; i++) h[i] = mix(mix(mix(by + (uint64_t)i * 0x9E3779B97F4A7C15u, how, how_len), "\n", 1), name, name_len);
    if (name_len > 2 && name[1] == ':') {
        wchar_t *path = bc_wide_path(name, name_len);
        for (int i = 0; i < 2; i++) h[i] = mix_file(h[i], path);
        free(path);
    }
    swprintf(out, MAX_PATH, L"%ls\\%016llx%016llx", folder, h[0], h[1]);
    return true;
}

// Writes the icon that `how` and `name` stand for, as it was given to `bloodcast_icon_keep`, and returns its side in pixels, or 0 when
// there is none. Without room in `out` it only says whether there is one.
uint64_t bloodcast_icon_kept(const uint8_t *how, size_t how_len, const uint8_t *name, size_t name_len, uint8_t *out, size_t cap) {
    wchar_t path[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA f;
    if (!kept_path(how, how_len, name, name_len, path) || !GetFileAttributesExW(path, GetFileExInfoStandard, &f) || is_old(&f)) return 0;
    const size_t len = f.nFileSizeLow, side = (size_t)lround(sqrt((double)len / 4));
    if (f.nFileSizeHigh || !side || side * side * 4 != len) return 0;
    if (!cap) return side;
    HANDLE file = len <= cap ? CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL) : INVALID_HANDLE_VALUE;
    DWORD got = 0;
    const bool ok = file != INVALID_HANDLE_VALUE && ReadFile(file, out, (DWORD)len, &got, NULL) && got == len;
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    return ok ? side : 0;
}

void bloodcast_icon_keep(const uint8_t *how, size_t how_len, const uint8_t *name, size_t name_len, const uint8_t *px, size_t len) {
    wchar_t path[MAX_PATH], fresh[MAX_PATH + 16];
    if (!len || len > 1 << 24 || !kept_path(how, how_len, name, name_len, path)) return;
    swprintf(fresh, MAX_PATH + 16, L"%ls.%lu", path, GetCurrentProcessId());
    HANDLE file = CreateFileW(fresh, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD put = 0;
    const bool ok = WriteFile(file, px, (DWORD)len, &put, NULL) && put == len;
    CloseHandle(file);
    // Whoever reads it finds all of it or nothing.
    if (!ok || !MoveFileExW(fresh, path, MOVEFILE_REPLACE_EXISTING)) DeleteFileW(fresh);
}

#define MAKER L"--icons"

typedef struct { uint8_t *lines; size_t len; } Lines;
static volatile LONG g_making_them;

static unsigned __stdcall have_them_made(void *of) {
    Lines *all = of;
    HANDLE in = NULL, to = NULL;
    SECURITY_ATTRIBUTES inherits = { .nLength = sizeof inherits, .bInheritHandle = TRUE };
    wchar_t self[MAX_PATH], line[MAX_PATH + 16];
    const DWORD n = GetModuleFileNameW(NULL, self, MAX_PATH);
    if (n && n < MAX_PATH && CreatePipe(&in, &to, &inherits, 0)) {
        SetHandleInformation(to, HANDLE_FLAG_INHERIT, 0);
        // It gets this one handle and no other.
        SIZE_T room = 0;
        InitializeProcThreadAttributeList(NULL, 1, 0, &room);
        STARTUPINFOEXW how = { .StartupInfo = { .cb = sizeof how, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = in }, .lpAttributeList = malloc(room) };
        PROCESS_INFORMATION child = {};
        swprintf(line, MAX_PATH + 16, L"\"%ls\" " MAKER, self);
        bool ok = how.lpAttributeList && InitializeProcThreadAttributeList(how.lpAttributeList, 1, 0, &room);
        if (ok) {
            ok = UpdateProcThreadAttribute(how.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &in, sizeof in, NULL, NULL)
                && CreateProcessW(self, line, NULL, NULL, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS | EXTENDED_STARTUPINFO_PRESENT, NULL, NULL, &how.StartupInfo, &child);
            DeleteProcThreadAttributeList(how.lpAttributeList);
        }
        free(how.lpAttributeList);
        CloseHandle(in);
        DWORD put = 0;
        for (size_t at = 0; ok && at < all->len; at += put) if (!WriteFile(to, all->lines + at, (DWORD)(all->len - at), &put, NULL) || !put) break;
        CloseHandle(to);
        if (ok) {
            WaitForSingleObject(child.hProcess, INFINITE);
            CloseHandle(child.hThread), CloseHandle(child.hProcess);
        }
    }
    free(all->lines), free(all);
    InterlockedExchange(&g_making_them, 0);
    return 0;
}

// Has another Bloodcast make the icons that `lines` ask for, see make_icons in art.blood. What the shell needs for that goes with it.
void bloodcast_icons_made(const uint8_t *lines, size_t len) {
    if (!len || len > 1 << 20 || InterlockedExchange(&g_making_them, 1)) return;
    Lines *all = malloc(sizeof *all);
    if (!all) abort();
    *all = (Lines){ (uint8_t *)text_of(lines, len), len };
    const uintptr_t thread = _beginthreadex(NULL, 0, have_them_made, all, 0, NULL);
    if (thread) { CloseHandle((HANDLE)thread); return; }
    free(all->lines), free(all);
    g_making_them = 0;
}

// Whether this process is that other one. Then it writes what it was asked for into `out`, as far as there is room.
uint64_t bloodcast_icons_asked(uint8_t *out, size_t cap) {
    int count = 0;
    wchar_t **said = CommandLineToArgvW(GetCommandLineW(), &count);
    const bool is = said && count == 2 && !wcscmp(said[1], MAKER);
    LocalFree(said);
    if (!is) return 0;
    size_t len = 0;
    DWORD got = 0;
    while (len < cap && ReadFile(GetStdHandle(STD_INPUT_HANDLE), out + len, (DWORD)min(cap - len, 1u << 20), &got, NULL) && got) len += got;
    return len;
}

// --- Pictures in files

// A copied picture by its number, which clipboard.c has. This one is for as long as that does not.
__attribute__((weak)) const uint8_t *bloodcast_picture(uint64_t id, size_t *len) { (void)id; *len = 0; return NULL; }

static bool box_of(float w, float h, float scale, float radius, size_t cap, size_t most, Box *b) {
    if (!(w * scale >= 0.5f) || !(h * scale >= 0.5f) || w * scale > 8192 || h * scale > 8192) return false;
    *b = (Box){ .w = (uint32_t)lroundf(w * scale), .h = (uint32_t)lroundf(h * scale), .grow = scale, .scale = scale, .radius = radius * scale };
    return room_of(b) <= cap && room_of(b) <= most;
}

// With the lock held: 1 with the picture in `out`, 2 when there is none, or 0 while it is being made.
static uint64_t fetch(Job *j, uint8_t *out) {
    if (!j->done) return 0;
    const uint64_t is = j->rgba ? 1 : 2;
    if (j->rgba) memcpy(out, j->rgba, room_of(&j->box));
    let_go(j);
    return is;
}

// Draws the picture of a file, or of the copied picture `#number`, into a box of `w` x `h` points at `scale`, as straight-alpha sRGB
// RGBA. Returns 1 when it is there, 0 while it is being made, or 2 when there is none.
uint64_t bloodcast_thumb(const uint8_t *bytes, size_t len, float w, float h, float scale, float radius, uint8_t *out, size_t cap) {
    Box b;
    listen();
    if (!len || !box_of(w, h, scale, radius, cap, SIZE_MAX, &b)) return 2;
    char *name = text_of(bytes, len), *key = malloc(len + 64);
    if (!key) abort();
    snprintf(key, len + 64, "thumb %ux%u %g %s", b.w, b.h, radius, name);
    AcquireSRWLockExclusive(&g_lock);
    Job *j = job_of(key);
    uint64_t is = j ? fetch(j, out) : 0;
    if (!j) {
        size_t n = 0;
        const uint8_t *picture = name[0] == '#' ? bloodcast_picture(strtoull(name + 1, NULL, 10), &n) : NULL;
        if (name[0] == '#' && (!picture || !n)) is = 2;
        else begin_job(key, THUMB, FOR_PICTURES, b, name, picture, n);
    }
    ReleaseSRWLockExclusive(&g_lock);
    free(key), free(name);
    return is;
}

// The same for a picture of an extension, one that it keeps or one on a site. A sign in one color gets `ink`.
uint64_t bloodcast_extension_thumb(const uint8_t *bytes, size_t len, float w, float h, float scale, float radius, uint32_t ink, uint8_t *out, size_t cap) {
    Box b;
    listen();
    if (!len || len >= 4096 || !box_of(w, h, scale, radius, cap, 2 << 20, &b)) return 2;
    char *name = text_of(bytes, len), *key = malloc(len + 64);
    if (!key) abort();
    snprintf(key, len + 64, "open %ux%u %x %s", b.w, b.h, ink, name);
    const bool site = !strncmp(name, "https://", 8);
    AcquireSRWLockExclusive(&g_lock);
    Job *j = job_of(key);
    uint64_t is = j ? fetch(j, out) : 0;
    if (!j) {
        size_t busy = 0;
        for (Job *o = g_jobs; o; o = o->next) busy += o->kind == OPEN && !o->done;
        if (busy < 4) begin_job(key, OPEN, site ? FOR_SITES : FOR_PICTURES, b, name, NULL, 0)->ink = ink;
    }
    ReleaseSRWLockExclusive(&g_lock);
    free(key), free(name);
    return is;
}

// Whether `text` is one character that is ordinary text, and not a picture.
static bool is_symbol(const wchar_t *text) { return text[0] && !text[1] && (text[0] & 0xF800) != 0xD800; }

// `lines` is a text on each line, and `out` gets 1 for each that can be drawn here and 0 for the others. Returns how many there are.
uint64_t bloodcast_emoji_known(const uint8_t *lines, size_t len, uint8_t *out, size_t cap) {
    size_t n = 0;
    for (size_t at = 0; at < len && n < cap; n++) {
        const uint8_t *end = memchr(lines + at, '\n', len - at);
        const size_t size = end ? (size_t)(end - lines) - at : len - at;
        wchar_t *text = bc_wide(lines + at, size);
        out[n] = text && (is_symbol(text) ? !heard_of(L"Segoe UI", text).missing : one_picture(text));
        free(text);
        at += size + 1;
    }
    return n;
}

#include "looks.inc"
