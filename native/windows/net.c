// The sound and its devices, media keys, staying awake, colors from the screen, facts about this computer and its lock; what is fetched
// from the internet, the extension market, folders, and the copies that are kept on the disk.
#include "host.h"
#include "copies.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <dwmapi.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <objbase.h>
#include <roapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <time.h>
#include <wincodec.h>
#include <wincred.h>
#include <windows.media.control.h>
#include <winhttp.h>
#include <winstring.h>
#include "posix.h"
#include "disk.inc"

// --- Back to the main thread

// What threads beside it found is told to a window that nobody sees. Its message wakes Bloodcast too.
typedef struct Later { void (*tell)(void *); void *data; struct Later *next; } Later;
static struct { SRWLOCK lock; Later *first, **last; HWND window; } ear = { SRWLOCK_INIT, NULL, &ear.first, NULL };

static void hear(void) {
    for (;;) {
        AcquireSRWLockExclusive(&ear.lock);
        Later *l = ear.first;
        if (l && !(ear.first = l->next)) ear.last = &ear.first;
        ReleaseSRWLockExclusive(&ear.lock);
        if (!l) return;
        l->tell(l->data);
        free(l);
    }
}

static LRESULT CALLBACK ear_hears(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message != WM_APP) return DefWindowProcW(window, message, w, l);
    hear();
    return 0;
}

// Before a thread is begun, on the main one.
static void prick_up(void) {
    if (ear.window) return;
    WNDCLASSW kind = { .lpfnWndProc = ear_hears, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"BloodcastEar" };
    RegisterClassW(&kind);
    ear.window = CreateWindowExW(0, kind.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, kind.hInstance, NULL);
}

static void wake(void) { if (ear.window) PostMessageW(ear.window, WM_APP, 0, 0); }

static void on_main(void (*tell)(void *), void *data) {
    Later *l = malloc(sizeof *l);
    if (!l) abort();
    *l = (Later){ tell, data, NULL };
    AcquireSRWLockExclusive(&ear.lock);
    *ear.last = l;
    ear.last = &l->next;
    ReleaseSRWLockExclusive(&ear.lock);
    wake();
}

static bool beside(void *(*work)(void *), void *data) {
    pthread_t thread;
    prick_up();
    return pthread_create(&thread, NULL, work, data) == 0 && !pthread_detach(thread);
}

// --- From the internet

typedef struct {
    wchar_t *url, *accept;
    size_t most, len;
    // It takes no answer from anywhere else than where it asked.
    bool stays;
    // Where it is counted what came, or NULL.
    _Atomic size_t *came;
    char *got;
    int status;
    void (*done)(const char *, size_t, int, void *);
    void *data;
} Fetch;

static void fetched(void *fetch) {
    Fetch *f = fetch;
    f->done(f->got, f->len, f->status, f->data);
    free(f->url), free(f->accept), free(f->got);
    free(f);
}

static bool set_number(HINTERNET on, DWORD what, DWORD value) { return WinHttpSetOption(on, what, &value, sizeof value); }

// Only ever asks with https, and sends no cookie and no login. Returns whether all of the answer came.
static bool fetch_now(Fetch *f, HINTERNET web) {
    wchar_t host[256], path[4700];
    URL_COMPONENTS at = { .dwStructSize = sizeof at, .lpszHostName = host, .dwHostNameLength = 256, .lpszUrlPath = path, .dwUrlPathLength = 4700, .dwUserNameLength = (DWORD)-1 };
    if (!WinHttpCrackUrl(f->url, 0, 0, &at) || at.nScheme != INTERNET_SCHEME_HTTPS || at.dwUserNameLength || !*host) return false;
    // What goes on for longer is for a large list.
    bool slow = f->most > 4 << 20, whole = false;
    int patience = slow ? 60000 : 15000;
    ULONGLONG end = GetTickCount64() + (slow ? 600000 : 30000);
    WinHttpSetTimeouts(web, 15000, 15000, 15000, patience);
    set_number(web, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, (DWORD)patience);
    // Windows before 11 refuses both together.
    if (!set_number(web, WINHTTP_OPTION_SECURE_PROTOCOLS, WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3) && !set_number(web, WINHTTP_OPTION_SECURE_PROTOCOLS, WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2)) return false;
    HINTERNET site = WinHttpConnect(web, host, at.nPort, 0);
    HINTERNET ask = site ? WinHttpOpenRequest(site, L"GET", path, NULL, WINHTTP_NO_REFERER, (LPCWSTR[]){ f->accept, NULL }, WINHTTP_FLAG_SECURE) : NULL;
    DWORD status = 0, size = sizeof status;
    if (!ask || !set_number(ask, WINHTTP_OPTION_DISABLE_FEATURE, WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION | (f->stays ? WINHTTP_DISABLE_REDIRECTS : 0))) goto done;
    set_number(ask, WINHTTP_OPTION_REDIRECT_POLICY, WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP);
    set_number(ask, WINHTTP_OPTION_MAX_HTTP_AUTOMATIC_REDIRECTS, 5);
    set_number(ask, WINHTTP_OPTION_DECOMPRESSION, WINHTTP_DECOMPRESSION_FLAG_ALL);
    if (!WinHttpSendRequest(ask, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(ask, NULL)) goto done;
    if (!WinHttpQueryHeaders(ask, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) goto done;
    f->status = (int)status;
    if (status < 200 || status >= 300) goto done;
    size_t cap = 0;
    while (GetTickCount64() < end) {
        if (cap - f->len < 16384) {
            char *more = realloc(f->got, cap = cap ? cap * 2 : 65536);
            if (!more) break;
            f->got = more;
        }
        DWORD n = 0;
        // One byte stays free for a zero.
        if (!WinHttpReadData(ask, f->got + f->len, (DWORD)(cap - f->len - 1 > 65536 ? 65536 : cap - f->len - 1), &n)) break;
        if (!n) { whole = true; break; }
        f->len += n;
        if (f->len > f->most) break;
        if (f->came) *f->came = f->len;
    }
    if (whole) f->got[f->len] = 0;
done:
    if (ask) WinHttpCloseHandle(ask);
    if (site) WinHttpCloseHandle(site);
    return whole;
}

static void *fetch_works(void *fetch) {
    Fetch *f = fetch;
    HINTERNET web = WinHttpOpen(L"Bloodcast", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!web || !fetch_now(f, web)) {
        free(f->got);
        f->got = NULL, f->len = 0;
    }
    if (web) WinHttpCloseHandle(web);
    on_main(fetched, f);
    return NULL;
}

// Gets one small file. `done` hears of it on the main thread: what came, or nothing when that failed or was longer than `most`, and what
// the server said, 0 when it was not reached. Nothing is kept.
static void fetch(const char *url, size_t len, const wchar_t *accept, size_t most, bool stays, _Atomic size_t *came, void (*done)(const char *, size_t, int, void *), void *data) {
    Fetch *f = calloc(1, sizeof *f);
    if (!f) abort();
    *f = (Fetch){ .url = bc_wide(url, len), .accept = _wcsdup(accept), .most = most, .stays = stays, .came = came, .done = done, .data = data };
    if (!f->url || !f->accept || !beside(fetch_works, f)) on_main(fetched, f);
}

// An answer that waits to be taken, once.
typedef struct { bool there; char *text; size_t len; } Told;
static Told latest, rates, notes;

static void forget_told(Told *t) {
    free(t->text);
    *t = (Told){};
}
static void keep_told(Told *t, const char *text, size_t len) {
    forget_told(t);
    t->there = true;
    if (len && (t->text = malloc(len))) memcpy(t->text, text, t->len = len);
}
// Its length, 0 when it does not fit, or -1 while there is none.
static int64_t take_told(Told *t, uint8_t *out, size_t cap) {
    hear();
    if (!t->there) return -1;
    int64_t n = t->len <= cap ? (int64_t)t->len : 0;
    if (n) memcpy(out, t->text, t->len);
    forget_told(t);
    return n;
}

static void got_latest(const char *said, size_t len, int status, void *data) {
    (void)len, (void)data;
    // In a text of GitHub's JSON the quotes have a backslash before them, so this is only ever the key.
    static const char key[] = "\"tag_name\":";
    const char *at = said ? strstr(said, key) : NULL;
    if (at) at += sizeof key - 1;
    while (at && *at == ' ') at++;
    const char *end = at && *at == '"' ? strchr(++at, '"') : NULL;
    if (status == 404) keep_told(&latest, "none", 4);
    else keep_told(&latest, at, end && end - at <= 24 ? (size_t)(end - at) : 0);
}
static void got_rates(const char *said, size_t len, int status, void *data) { (void)status, (void)data; keep_told(&rates, said, len); }
static void got_notes(const char *said, size_t len, int status, void *data) { (void)status, (void)data; keep_told(&notes, said, len); }

// Asks `url`, GitHub's record of the latest release, for its version number. It is only told: nothing of the release is fetched or run.
void bloodcast_ask_latest(const uint8_t *url, size_t len) {
    forget_told(&latest);
    fetch((const char *)url, len, L"application/vnd.github+json", 4 << 20, false, NULL, got_latest, NULL);
}
// The version GitHub told, once, or `none` when nothing was released. 0 when there was no usable answer, or -1 while there is none yet.
int64_t bloodcast_latest(uint8_t *out, size_t cap) { return take_told(&latest, out, cap); }

void bloodcast_ask_rates(const uint8_t *url, size_t len) {
    forget_told(&rates);
    fetch((const char *)url, len, L"application/json", 65536, false, NULL, got_rates, NULL);
}
int64_t bloodcast_rates(uint8_t *out, size_t cap) { return take_told(&rates, out, cap); }

void bloodcast_ask_log(const uint8_t *url, size_t len) {
    forget_told(&notes);
    fetch((const char *)url, len, L"application/vnd.github+json", 2 << 20, false, NULL, got_notes, NULL);
}
int64_t bloodcast_log_size(void) { hear(); return notes.there ? (int64_t)notes.len : -1; }
uint64_t bloodcast_log(uint8_t *out, size_t cap) { int64_t n = take_told(&notes, out, cap); return n > 0 ? (uint64_t)n : 0; }

// Writes the changelog that is inside the app, and returns its length.
uint64_t bloodcast_shipped_log(uint8_t *out, size_t cap) {
    static const uint8_t shipped[] = {
#embed "../../CHANGELOG.md"
    };
    return sizeof shipped > cap ? 0 : bc_give(shipped, sizeof shipped, out, cap);
}

// --- The extension market

#include "../market.h"

static void market_wake(void) { wake(); }

static char *market_cache_dir(void) {
    PWSTR base = NULL;
    char *to = NULL, *out = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &base)) && (to = bc_utf8_path(base, NULL)) && (out = malloc(strlen(to) + 11))) sprintf(out, "%s/Bloodcast", to);
    CoTaskMemFree(base);
    free(to);
    return out;
}

static void market_got(const char *data, size_t len, int status, void *job) { market_received(job, data, status == 200 ? len : 0); }

static _Atomic size_t market_counted[2], *market_counts = market_counted;
static size_t market_came(void) { return *market_counts; }

static void market_download(const char *url, size_t limit, MarketJob *job) {
    // The one before may still be on its way, and counts for nobody any more.
    market_counts = &market_counted[market_counts == market_counted];
    *market_counts = 0;
    fetch(url, strlen(url), L"application/octet-stream", limit, true, market_counts, market_got, job);
}

// --- What is in a folder

#define FOLDER_WAIT_MS 40
#define FOLDER_MOST 20000
// So many may hang on folders that do not answer before there is no asking for more.
#define FOLDER_THREADS 8

static struct {
    SRWLOCK lock;
    CONDITION_VARIABLE read;
    uint64_t wanted;
    unsigned threads;
    // The answer to the last request, and whether nobody took it yet.
    char *text;
    size_t len;
    bool there;
} folder = { .lock = SRWLOCK_INIT, .read = CONDITION_VARIABLE_INIT };

typedef struct { uint64_t number; bool dated; char path[]; } FolderAsked;

static void *read_folder(void *arg) {
    FolderAsked *asked = arg;
    size_t cap = 4096, len = 0;
    unsigned n = 0;
    char *text = malloc(cap), name[MAX_PATH * 3 + 1];
    wchar_t *path = disk_path(asked->path), *all = path ? disk_under(path, L"*") : NULL;
    WIN32_FIND_DATAW e;
    // A share that is away would otherwise ask the user for a disk.
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, NULL);
    HANDLE look = all ? FindFirstFileExW(all, FindExInfoBasic, &e, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH) : INVALID_HANDLE_VALUE;
    DWORD why = look == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    // The top of an empty disk has not even itself in it.
    if (text) text[len++] = !why || why == ERROR_FILE_NOT_FOUND ? '+' : why == ERROR_ACCESS_DENIED ? '-' : '?', text[len++] = '\n';
    for (bool more = text && look != INVALID_HANDLE_VALUE; more && n < FOLDER_MOST; more = FindNextFileW(look, &e)) {
        // What Explorer hides too, such as desktop.ini.
        if (!wcscmp(e.cFileName, L".") || !wcscmp(e.cFileName, L"..") || (e.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)) continue;
        // One that is no text can neither be shown nor typed.
        int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, e.cFileName, -1, name, sizeof name, NULL, NULL);
        if (size < 2) continue;
        if (len + (size_t)size + 32 > cap) {
            char *bigger = realloc(text, cap * 2);
            if (!bigger) break;
            text = bigger, cap *= 2;
        }
        text[len++] = e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? 'd' : 'f';
        // Since when it is there: a file that is downloaded or copied is made in its folder.
        if (asked->dated) len += (size_t)snprintf(text + len, 24, "%lld\t", (long long)(((uint64_t)e.ftCreationTime.dwHighDateTime << 32 | e.ftCreationTime.dwLowDateTime) / 10000000) - 11644473600);
        memcpy(text + len, name, (size_t)size - 1);
        len += (size_t)size - 1;
        text[len++] = '\n';
        n++;
    }
    if (look != INVALID_HANDLE_VALUE) FindClose(look);
    free(path), free(all);
    AcquireSRWLockExclusive(&folder.lock);
    folder.threads--;
    bool mine = asked->number == folder.wanted && text;
    if (mine) {
        free(folder.text);
        folder.text = text, folder.len = len, folder.there = true;
        WakeConditionVariable(&folder.read);
    }
    ReleaseSRWLockExclusive(&folder.lock);
    if (mine) wake();
    else free(text);
    free(asked);
    return NULL;
}

// See folders.inc for this and the next.
void bloodcast_list_folder(uint64_t dated, const uint8_t *path, size_t len) {
    AcquireSRWLockExclusive(&folder.lock);
    uint64_t number = ++folder.wanted;
    free(folder.text);
    folder.text = NULL, folder.len = 0, folder.there = false;
    FolderAsked *asked = len && folder.threads < FOLDER_THREADS ? malloc(sizeof *asked + len + 1) : NULL;
    if (asked) {
        asked->number = number;
        asked->dated = dated != 0;
        memcpy(asked->path, path, len);
        asked->path[len] = 0;
        if (beside(read_folder, asked)) {
            folder.threads++;
            ULONGLONG now = GetTickCount64(), until = now + FOLDER_WAIT_MS;
            while (!folder.there && now < until && SleepConditionVariableSRW(&folder.read, &folder.lock, (DWORD)(until - now), 0)) now = GetTickCount64();
        } else free(asked);
    }
    ReleaseSRWLockExclusive(&folder.lock);
}

uint64_t bloodcast_folder(uint8_t *out, size_t cap) {
    AcquireSRWLockExclusive(&folder.lock);
    size_t need = folder.there ? folder.len : 0;
    if (need && need <= cap) {
        memcpy(out, folder.text, need);
        free(folder.text);
        folder.text = NULL, folder.len = 0, folder.there = false;
    }
    ReleaseSRWLockExclusive(&folder.lock);
    return need;
}

// Only macOS can unpack a backup made of files. This tells `read_backup` so.
uint64_t bloodcast_backup_files(const uint8_t *file, size_t len, uint8_t *out, size_t cap) {
    (void)file, (void)len;
    return cap < 9 ? 0 : bc_give("elsewhere", 9, out, cap);
}

// --- Kept copies

#include "../kept_copies.h"

static void copies_wake(void) { wake(); }

#ifndef COPIES_NAME
#define COPIES_NAME L"Bloodcast/Kept copies"
#endif

// The key is in the Credential Manager of Windows, for this user alone.
static int copies_key(uint8_t key[SEAL_KEY], bool make) {
    CREDENTIALW *kept = NULL;
    if (CredReadW(COPIES_NAME, CRED_TYPE_GENERIC, 0, &kept)) {
        bool ok = kept->CredentialBlobSize == SEAL_KEY;
        if (ok) memcpy(key, kept->CredentialBlob, SEAL_KEY);
        SecureZeroMemory(kept->CredentialBlob, kept->CredentialBlobSize);
        CredFree(kept);
        return ok ? 1 : -1;
    }
    if (GetLastError() != ERROR_NOT_FOUND) return -1;
    if (!make) return 0;
    if (getentropy(key, SEAL_KEY)) return -1;
    CREDENTIALW new = { .Type = CRED_TYPE_GENERIC, .TargetName = (LPWSTR)COPIES_NAME, .UserName = (LPWSTR)L"Bloodcast", .CredentialBlob = key, .CredentialBlobSize = SEAL_KEY, .Persist = CRED_PERSIST_LOCAL_MACHINE };
    return CredWriteW(&new, 0) ? 1 : -1;
}

static void copies_forget_key(void) { CredDeleteW(COPIES_NAME, CRED_TYPE_GENERIC, 0); }

uint64_t bc_copies_keep(const uint8_t *path, size_t path_len, const uint8_t *text, size_t len, const uint8_t *packed, size_t more) { prick_up(); return copies_keep(path, path_len, text, len, packed, more); }
const uint8_t *bc_copies_opened(size_t *len, const uint8_t **packed, size_t *more) { return copies_opened(len, packed, more); }
void bc_copies_let_go(void) { copies_let_go(); }

// --- Sound

// A device that is being connected can still be asked: what it can't do yet it refuses.
static const CLSID DEVICES = { 0xBCDE0395, 0xE52F, 0x467C, { 0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E } };
static const IID AS_DEVICES = { 0xA95664D2, 0x9614, 0x4F35, { 0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6 } };
static const IID AS_VOLUME = { 0x5CDF2C82, 0x841E, 0x4546, { 0x97, 0x22, 0x0C, 0xF7, 0x40, 0x78, 0x22, 0x9A } };
static const PROPERTYKEY DEVICE_NAME = { { 0xA45C254E, 0xDF1C, 0x4EFD, { 0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0 } }, 14 };

static IMMDeviceEnumerator *sound_devices(void) {
    IMMDeviceEnumerator *all = NULL;
    return SUCCEEDED(CoCreateInstance(&DEVICES, NULL, CLSCTX_ALL, &AS_DEVICES, (void **)&all)) ? all : NULL;
}

static IAudioEndpointVolume *volume_of(bool in) {
    IMMDeviceEnumerator *all = sound_devices();
    IMMDevice *device = NULL;
    IAudioEndpointVolume *volume = NULL;
    if (all && SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(all, in ? eCapture : eRender, eConsole, &device))) {
        if (FAILED(IMMDevice_Activate(device, &AS_VOLUME, CLSCTX_ALL, NULL, (void **)&volume))) volume = NULL;
        IMMDevice_Release(device);
    }
    if (all) IMMDeviceEnumerator_Release(all);
    return volume;
}

// Nothing is late with that here.
uint64_t bloodcast_volume_told(uint8_t *out, size_t cap) { (void)out, (void)cap; return 0; }

// Changes the sound and returns the volume in percent, -1 for silent, or -2 when there is no device for it.
// `what` is 0 to set the volume to `amount`, 1 and 2 to go up and down by it, 3 to mute or go on, and 4 to do
// that with the microphone: with 1 as the `amount` to mute, with 2 to go on, and with 0 the other way round than it is.
int64_t bloodcast_volume(uint64_t what, uint64_t amount) {
    HRESULT began = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    IAudioEndpointVolume *v = volume_of(what == 4);
    float part = 0;
    BOOL mute = FALSE;
    int64_t told = -2;
    if (!v || FAILED(IAudioEndpointVolume_GetMasterVolumeLevelScalar(v, &part)) || FAILED(IAudioEndpointVolume_GetMute(v, &mute))) goto done;
    int level = (int)(part * 100 + 0.5f), by = amount > 100 ? 100 : (int)amount;
    if (what >= 3) {
        BOOL to = amount ? amount == 1 : !mute;
        if (to == mute || SUCCEEDED(IAudioEndpointVolume_SetMute(v, to, NULL))) told = to ? -1 : level;
        goto done;
    }
    int to = what == 0 ? by : what == 1 ? (level + by > 100 ? 100 : level + by) : level > by ? level - by : 0;
    if (FAILED(IAudioEndpointVolume_SetMasterVolumeLevelScalar(v, (float)to / 100, NULL))) goto done;
    // Whoever turns it up wants to hear it.
    if (mute && what != 2 && to > 0 && SUCCEEDED(IAudioEndpointVolume_SetMute(v, FALSE, NULL))) mute = FALSE;
    told = mute ? -1 : to;
done:
    if (v) IAudioEndpointVolume_Release(v);
    if (SUCCEEDED(began)) CoUninitialize();
    return told;
}

// So long after it was asked for, nobody waits for it any more.
#define SOUNDS_STALE_MS 2000

typedef struct { uint64_t what, number; wchar_t *id; char *said; size_t len, cap; } SoundAsked;
static struct { uint64_t number; ULONGLONG since; char *answer; } sounds;

static void say_sound(SoundAsked *q, const char *text) {
    size_t n = strlen(text);
    if (q->len + n + 1 > q->cap) {
        size_t cap = (q->len + n + 1) * 2;
        char *more = realloc(q->said, cap);
        if (!more) return;
        q->said = more, q->cap = cap;
    }
    memcpy(q->said + q->len, text, n + 1);
    q->len += n;
}

static void say_words(SoundAsked *q, const wchar_t *wide) {
    char *text = bc_utf8(wide, NULL);
    for (char *c = text; c && *c; c++) if ((unsigned char)*c < ' ') *c = ' ';
    if (text) say_sound(q, text);
    free(text);
}

// Those that are connected, a line each, see `read_sounds` in sounds.blood. Returns whether the audio service answered.
static bool say_devices(SoundAsked *q, IMMDeviceEnumerator *all, bool in) {
    IMMDeviceCollection *some = NULL;
    IMMDevice *used = NULL;
    wchar_t *used_id = NULL;
    UINT count = 0;
    if (FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(all, in ? eCapture : eRender, DEVICE_STATE_ACTIVE, &some)) || FAILED(IMMDeviceCollection_GetCount(some, &count))) return false;
    if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(all, in ? eCapture : eRender, eConsole, &used))) IMMDevice_GetId(used, &used_id), IMMDevice_Release(used);
    for (UINT i = 0; i < count; i++) {
        IMMDevice *one = NULL;
        IPropertyStore *about = NULL;
        wchar_t *id = NULL;
        PROPVARIANT name = {};
        if (FAILED(IMMDeviceCollection_Item(some, i, &one))) continue;
        if (SUCCEEDED(IMMDevice_GetId(one, &id))) {
            if (SUCCEEDED(IMMDevice_OpenPropertyStore(one, STGM_READ, &about))) IPropertyStore_GetValue(about, &DEVICE_NAME, &name), IPropertyStore_Release(about);
            say_sound(q, in ? "in\t" : "out\t");
            say_sound(q, used_id && !wcscmp(id, used_id) ? "1\t" : "0\t");
            say_words(q, id);
            say_sound(q, "\t");
            if (name.vt == VT_LPWSTR) say_words(q, name.pwszVal);
            say_sound(q, "\n");
            PropVariantClear(&name);
            CoTaskMemFree(id);
        }
        IMMDevice_Release(one);
    }
    CoTaskMemFree(used_id);
    IMMDeviceCollection_Release(some);
    return true;
}

static void sounds_known(void *asked) {
    SoundAsked *q = asked;
    if (q->number == sounds.number && sounds.since) {
        free(sounds.answer);
        sounds.answer = q->said;
    } else free(q->said);
    free(q->id);
    free(q);
}

static void *sounds_work(void *asked) {
    SoundAsked *q = asked;
    HRESULT began = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *all = sound_devices();
    if (q->what) {
        IMMDevice *device = NULL;
        DWORD state = 0;
        bool there = all && q->id && SUCCEEDED(IMMDeviceEnumerator_GetDevice(all, q->id, &device)) && SUCCEEDED(IMMDevice_GetState(device, &state)) && state == DEVICE_STATE_ACTIVE;
        if (device) IMMDevice_Release(device);
        // Windows has no way for an app to choose the device for all others. Its own settings do, so they open.
        if (there) ShellExecuteW(NULL, L"open", L"ms-settings:sound", NULL, NULL, SW_SHOWNORMAL);
        say_sound(q, there ? "settings" : "gone");
    } else {
        say_sound(q, "here\n");
        if (!all || !say_devices(q, all, false) || !say_devices(q, all, true)) q->len = 0, say_sound(q, "none");
    }
    if (all) IMMDeviceEnumerator_Release(all);
    if (SUCCEEDED(began)) CoUninitialize();
    on_main(sounds_known, q);
    return NULL;
}

// Looks for the sound devices, or with 1 and 2 opens the settings where the one that is known by `id` can be chosen.
void bloodcast_sounds_ask(uint64_t what, const uint8_t *id, size_t len) {
    SoundAsked *q = calloc(1, sizeof *q);
    if (!q) return;
    free(sounds.answer);
    sounds.answer = NULL;
    sounds.since = GetTickCount64();
    *q = (SoundAsked){ .what = what, .number = ++sounds.number, .id = bc_wide(id, len) };
    if (!beside(sounds_work, q)) on_main(sounds_known, q);
}

// How that ended, once, or nothing while the audio service has not answered: `here` and a line for each, or `settings`, `gone`, `late` or `none`.
uint64_t bloodcast_sounds_told(uint8_t *out, size_t cap) {
    hear();
    if (!sounds.since || (!sounds.answer && GetTickCount64() - sounds.since < SOUNDS_STALE_MS)) return 0;
    const char *told = sounds.answer ? sounds.answer : "late";
    uint64_t n = strlen(told) > cap ? 0 : bc_give(told, strlen(told), out, cap);
    free(sounds.answer);
    sounds.answer = NULL;
    sounds.since = 0;
    return n;
}

// --- What plays

#define MEDIA_WAIT_MS 1500
typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSessionManagerStatics PlayersStart;
typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSessionManager Players;
typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSession Player;
typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSessionPlaybackInfo PlayerState;
typedef __FIVectorView_1_Windows__CMedia__CControl__CGlobalSystemMediaTransportControlsSession PlayerList;
typedef __FIAsyncOperation_1_Windows__CMedia__CControl__CGlobalSystemMediaTransportControlsSessionManager PlayersSoon;
static const IID AS_PLAYERS_START = { 0x2050C4EE, 0x11A0, 0x57DE, { 0xAE, 0xD7, 0xC9, 0x7C, 0x70, 0x33, 0x82, 0x45 } };
static const IID AS_SOON = { 0x00000036, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

static bool came_soon(void *operation, ULONGLONG until) {
    IAsyncInfo *info = NULL;
    AsyncStatus now = Started;
    if (FAILED(IUnknown_QueryInterface((IUnknown *)operation, &AS_SOON, (void **)&info))) return false;
    while (SUCCEEDED(IAsyncInfo_get_Status(info, &now)) && now == Started && GetTickCount64() < until) Sleep(5);
    IAsyncInfo_Release(info);
    return now == Completed;
}

// 3 for one that plays, 2 for one that is paused, 1 for another.
static int player_state(Player *p) {
    PlayerState *is = NULL;
    __x_ABI_CWindows_CMedia_CControl_CGlobalSystemMediaTransportControlsSessionPlaybackStatus now = 0;
    if (FAILED(p->lpVtbl->GetPlaybackInfo(p, &is)) || !is) return 1;
    is->lpVtbl->get_PlaybackStatus(is, &now);
    is->lpVtbl->Release(is);
    return now == GlobalSystemMediaTransportControlsSessionPlaybackStatus_Playing ? 3 : now == GlobalSystemMediaTransportControlsSessionPlaybackStatus_Paused ? 2 : 1;
}

static bool press_player(uint64_t which, ULONGLONG until) {
    HSTRING_HEADER head;
    HSTRING name = NULL;
    PlayersStart *start = NULL;
    PlayersSoon *soon = NULL;
    Players *all = NULL;
    PlayerList *list = NULL;
    Player *best = NULL;
    unsigned count = 0;
    int state = 0;
    boolean took = false;
    const wchar_t *kind = RuntimeClass_Windows_Media_Control_GlobalSystemMediaTransportControlsSessionManager;
    if (FAILED(WindowsCreateStringReference(kind, (UINT32)wcslen(kind), &head, &name)) || FAILED(RoGetActivationFactory(name, &AS_PLAYERS_START, (void **)&start))) return false;
    if (SUCCEEDED(start->lpVtbl->RequestAsync(start, &soon)) && came_soon(soon, until) && SUCCEEDED(soon->lpVtbl->GetResults(soon, &all)) && all && SUCCEEDED(all->lpVtbl->GetSessions(all, &list))) list->lpVtbl->get_Size(list, &count);
    for (unsigned i = 0; i < count && state < 3; i++) {
        Player *one = NULL;
        if (FAILED(list->lpVtbl->GetAt(list, i, &one)) || !one) continue;
        int now = player_state(one);
        if (now <= state) { one->lpVtbl->Release(one); continue; }
        if (best) best->lpVtbl->Release(best);
        best = one, state = now;
    }
    if (best) {
        __FIAsyncOperation_1_boolean *press = NULL;
        HRESULT how = which == 0 ? best->lpVtbl->TryTogglePlayPauseAsync(best, &press) : which == 1 ? best->lpVtbl->TrySkipNextAsync(best, &press) : best->lpVtbl->TrySkipPreviousAsync(best, &press);
        if (SUCCEEDED(how) && press) {
            if (!came_soon(press, until) || FAILED(press->lpVtbl->GetResults(press, &took))) took = false;
            press->lpVtbl->Release(press);
        }
        best->lpVtbl->Release(best);
    }
    if (list) list->lpVtbl->Release(list);
    if (all) all->lpVtbl->Release(all);
    if (soon) soon->lpVtbl->Release(soon);
    start->lpVtbl->Release(start);
    return took;
}

// The asker and the thread that asks both have it, and the last one lets it go.
typedef struct { uint64_t which; ULONGLONG until; HANDLE done; _Atomic bool took; _Atomic int held; } Pressed;
static void let_press_go(Pressed *p) { if (--p->held == 0) { CloseHandle(p->done); free(p); } }

static void *press_work(void *pressed) {
    Pressed *p = pressed;
    if (SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED))) {
        p->took = press_player(p->which, p->until);
        RoUninitialize();
    }
    SetEvent(p->done);
    let_press_go(p);
    return NULL;
}

// Tells the app that plays, or else one that is paused: 0 play or pause, 1 next, 2 previous. Returns 0 when there is none, or it did not take that.
uint64_t bloodcast_media(uint64_t which) {
    Pressed *p = calloc(1, sizeof *p);
    if (!p || !(p->done = CreateEventW(NULL, TRUE, FALSE, NULL))) { free(p); return 0; }
    p->which = which, p->until = GetTickCount64() + MEDIA_WAIT_MS, p->held = 2;
    if (!beside(press_work, p)) p->held = 1;
    else WaitForSingleObject(p->done, MEDIA_WAIT_MS + 200);
    bool took = p->took;
    let_press_go(p);
    return took;
}

// --- Staying awake, and the lock

static HANDLE awake, timing;

// Ends with Bloodcast too. `powercfg /requests` shows it.
static bool hold(HANDLE *held, const wchar_t *why, bool display) {
    REASON_CONTEXT reason = { .Version = POWER_REQUEST_CONTEXT_VERSION, .Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING, .Reason.SimpleReasonString = (LPWSTR)why };
    HANDLE made = PowerCreateRequest(&reason);
    if (made == INVALID_HANDLE_VALUE) return false;
    if (!PowerSetRequest(made, PowerRequestSystemRequired) || (display && !PowerSetRequest(made, PowerRequestDisplayRequired))) { CloseHandle(made); return false; }
    *held = made;
    return true;
}
static void let_go(HANDLE *held) { if (*held) CloseHandle(*held), *held = NULL; }

uint64_t bloodcast_stay_awake(uint64_t on) {
    if (!on) { let_go(&awake); return 1; }
    return awake || hold(&awake, L"Keep Awake", true);
}

// Has the computer not sleep by itself while a timer runs, or no longer. The display may go off meanwhile.
void bloodcast_keep_time(uint64_t on) {
    if (!on) let_go(&timing);
    else if (!timing) hold(&timing, L"A timer is running", false);
}

uint64_t bloodcast_lock_screen(void) { return LockWorkStation() != 0; }

// --- The calendar

// The calendars of Windows are only for apps from the Store that Microsoft let have `appointmentsSystem`. Without a package an app gets
// no store at all from `RequestStoreAsync`. See events.blood: there is nobody to ask, and no calendar.
#define NO_CALENDAR (UINT64_MAX - 1)
uint64_t bloodcast_events_right(void) { return 1; }
void bloodcast_events_ask(void) {}
void bloodcast_events_read(uint64_t days) { (void)days; }
uint64_t bloodcast_events(uint8_t *out, size_t cap) { (void)out, (void)cap; return NO_CALENDAR; }
void bloodcast_events_drop(void) {}

// --- About this computer, see machine.blood

// The address that this computer talks to other networks with. Connecting a datagram socket sends nothing: it only chooses the way.
static bool own_address(int family, SOCKADDR_INET *own) {
    SOCKADDR_INET to = {};
    int size = family == AF_INET ? sizeof to.Ipv4 : sizeof to.Ipv6;
    to.si_family = (ADDRESS_FAMILY)family;
    // Addresses that are set aside for examples.
    if (family == AF_INET) to.Ipv4.sin_port = htons(9), inet_pton(AF_INET, "192.0.2.1", &to.Ipv4.sin_addr);
    else to.Ipv6.sin6_port = htons(9), inet_pton(AF_INET6, "2001:db8::1", &to.Ipv6.sin6_addr);
    SOCKET s = socket(family, SOCK_DGRAM, 0);
    if (s == INVALID_SOCKET) return false;
    bool there = !connect(s, (struct sockaddr *)&to, size) && !getsockname(s, (struct sockaddr *)own, &(int){ sizeof *own });
    closesocket(s);
    return there;
}

static const char *kind_of(const SOCKADDR_INET *own) {
    const char *kind = "";
    ULONG size = 32768, how;
    IP_ADAPTER_ADDRESSES *all = NULL;
    do {
        free(all);
        all = malloc(size);
        how = all ? GetAdaptersAddresses(own->si_family, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, NULL, all, &size) : ERROR_OUTOFMEMORY;
    } while (how == ERROR_BUFFER_OVERFLOW);
    for (IP_ADAPTER_ADDRESSES *a = how ? NULL : all; a; a = a->Next) for (IP_ADAPTER_UNICAST_ADDRESS *u = a->FirstUnicastAddress; u; u = u->Next) {
        const SOCKADDR_INET *is = (const SOCKADDR_INET *)u->Address.lpSockaddr;
        if (own->si_family == AF_INET ? memcmp(&is->Ipv4.sin_addr, &own->Ipv4.sin_addr, sizeof(IN_ADDR)) : memcmp(&is->Ipv6.sin6_addr, &own->Ipv6.sin6_addr, sizeof(IN6_ADDR))) continue;
        switch (a->IfType) {
            case IF_TYPE_IEEE80211: kind = "Wi-Fi"; break;
            case IF_TYPE_ETHERNET_CSMACD: kind = "Ethernet"; break;
            case IF_TYPE_PPP: case IF_TYPE_TUNNEL: case IF_TYPE_PROP_VIRTUAL: kind = "VPN"; break;
        }
    }
    free(all);
    return kind;
}

static void address(char *out, size_t cap) {
    WSADATA began;
    SOCKADDR_INET own = {};
    char text[INET6_ADDRSTRLEN] = "";
    if (WSAStartup(MAKEWORD(2, 2), &began)) return;
    if (own_address(AF_INET, &own) || own_address(AF_INET6, &own)) {
        inet_ntop(own.si_family, own.si_family == AF_INET ? (void *)&own.Ipv4.sin_addr : (void *)&own.Ipv6.sin6_addr, text, sizeof text);
        snprintf(out, cap, "%s\t%s", text, kind_of(&own));
    }
    WSACleanup();
}

static void battery(char *out, size_t cap) {
    SYSTEM_POWER_STATUS p;
    enum { CHARGING = 8, NO_BATTERY = 128, UNKNOWN = 255 };
    if (!GetSystemPowerStatus(&p) || p.BatteryFlag == UNKNOWN || (p.BatteryFlag & NO_BATTERY) || p.BatteryLifePercent > 100) return;
    bool charging = p.BatteryFlag & CHARGING, mains = p.ACLineStatus == 1;
    // How long it takes to be full Windows does not tell.
    int minutes = !charging && !mains && p.BatteryLifeTime != (DWORD)-1 ? (int)(p.BatteryLifeTime / 60) : -1;
    snprintf(out, cap, "%d\t%s\t%d", p.BatteryLifePercent, charging ? "charging" : !mains ? "battery" : p.BatteryLifePercent == 100 ? "full" : "mains", minutes);
}

static void registered(const wchar_t *key, const wchar_t *name, char *out, size_t cap) {
    wchar_t wide[200];
    DWORD size = sizeof wide;
    *out = 0;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, NULL, wide, &size)) return;
    char *text = bc_utf8(wide, NULL), *from = text;
    while (from && *from == ' ') from++;
    for (size_t n = from ? strlen(from) : 0; n && from[n - 1] == ' ';) from[--n] = 0;
    for (char *c = from; c && *c; c++) if (*c == '\t') *c = ' ';
    if (from) snprintf(out, cap, "%s", from);
    free(text);
}

NTSYSAPI NTSTATUS NTAPI RtlGetVersion(PRTL_OSVERSIONINFOW about);

static void windows(char *out, size_t cap) {
    static const wchar_t *const key = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    RTL_OSVERSIONINFOW about = { .dwOSVersionInfoSize = sizeof about };
    char name[200], shown[40], chip[200];
    DWORD fix = 0, size = sizeof fix;
    RtlGetVersion(&about);
    registered(key, L"ProductName", name, sizeof name);
    registered(key, L"DisplayVersion", shown, sizeof shown);
    if (!*shown) registered(key, L"ReleaseId", shown, sizeof shown);
    registered(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString", chip, sizeof chip);
    RegGetValueW(HKEY_LOCAL_MACHINE, key, L"UBR", RRF_RT_REG_DWORD, NULL, &fix, &size);
    // Windows 11 still calls itself 10 there.
    if (about.dwBuildNumber >= 22000 && !strncmp(name, "Windows 10", 10)) name[9] = '1';
    snprintf(out, cap, "%s%s%s (%lu.%lu)\t%s", *name ? name : "Windows", *shown ? " " : "", shown, about.dwBuildNumber, fix, chip);
}

// Writes fact number `which`, in parts that are apart by tabs, and returns the length.
uint64_t bloodcast_machine(uint64_t which, uint8_t *out, size_t cap) {
    char text[1000] = "";
    switch (which) {
        case 0: address(text, sizeof text); break;
        case 1: battery(text, sizeof text); break;
        case 2: {
            PWSTR home = NULL;
            ULARGE_INTEGER open, all;
            if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Profile, 0, NULL, &home)) && GetDiskFreeSpaceExW(home, &open, &all, NULL)) snprintf(text, sizeof text, "%llu\t%llu", open.QuadPart, all.QuadPart);
            CoTaskMemFree(home);
            break;
        }
        case 3: {
            MEMORYSTATUSEX m = { .dwLength = sizeof m };
            if (GlobalMemoryStatusEx(&m)) snprintf(text, sizeof text, "%llu\t%llu", m.ullTotalPhys - m.ullAvailPhys, m.ullTotalPhys);
            break;
        }
        case 4: snprintf(text, sizeof text, "%llu", GetTickCount64() / 1000); break;
        case 5: windows(text, sizeof text); break;
        default: {
            wchar_t host[256] = L"";
            DWORD size = 256;
            GetComputerNameExW(ComputerNamePhysicalDnsHostname, host, &size);
            char *name = bc_utf8(host, NULL);
            snprintf(text, sizeof text, "%s\t", name ? name : "");
            free(name);
        }
    }
    size_t len = strlen(text);
    return len > cap ? 0 : bc_give(text, len, out, cap);
}

// --- A color from the screen

// A still picture of all displays lies over them, with a magnifier on it, until one of its pixels is chosen. So no other app gets the
// click, and nothing moves away under it.
enum { GAVE_UP = -1, NOTHING_NEW = -2 };
// The magnifier shows so many pixels across, each so large, in a circle.
enum { SEEN = 15, CELL = 9, RIM = 4, AWAY = 22 };
static bool picking;
static int64_t picked = NOTHING_NEW;

typedef struct {
    HDC shot, lens;
    HBITMAP shot_map, lens_map;
    uint32_t *shot_px, *lens_px;
    int left, top, wide, tall;
    int cell, across, line, away;
    // Where the pointer is in the picture, and where the magnifier was drawn.
    int x, y;
    RECT shown;
    bool active;
    int64_t rgb;
} Picker;

static void chosen(void *rgb) {
    picking = false;
    picked = (intptr_t)rgb;
}

static HDC canvas(HBITMAP *map, uint32_t **px, int wide, int tall) {
    BITMAPINFO how = { .bmiHeader = { .biSize = sizeof(BITMAPINFOHEADER), .biWidth = wide, .biHeight = -tall, .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB } };
    HDC dc = CreateCompatibleDC(NULL);
    *map = dc ? CreateDIBSection(NULL, &how, DIB_RGB_COLORS, (void **)px, NULL, 0) : NULL;
    if (*map) SelectObject(dc, *map);
    return dc;
}

static uint32_t pixel_at(const Picker *p, int x, int y) { return x < 0 || y < 0 || x >= p->wide || y >= p->tall ? 0 : p->shot_px[(size_t)y * (size_t)p->wide + (size_t)x] & 0xffffff; }

// The magnifier goes to the other side of the pointer where the screen ends.
static RECT lens_place(const Picker *p) {
    MONITORINFO on = { .cbSize = sizeof on };
    GetMonitorInfoW(MonitorFromPoint((POINT){ p->x + p->left, p->y + p->top }, MONITOR_DEFAULTTONEAREST), &on);
    int x = p->x + p->away, y = p->y + p->away;
    if (x + p->across > on.rcMonitor.right - p->left) x = p->x - p->away - p->across;
    if (y + p->across > on.rcMonitor.bottom - p->top) y = p->y - p->away - p->across;
    return (RECT){ x, y, x + p->across, y + p->across };
}

static void draw_lens(Picker *p) {
    int across = p->across, cell = p->cell, line = p->line, first = SEEN / 2 * cell, last = first + cell - 1;
    double middle = (across - 1) / 2.0;
    for (int row = 0; row < across; row++) for (int col = 0; col < across; col++) {
        double off = __builtin_sqrt((row - middle) * (row - middle) + (col - middle) * (col - middle));
        // The one that a click takes has a frame, black inside white, that shows on every color.
        bool in = row >= first - line && row <= last + line && col >= first - line && col <= last + line, edge = row < first || row > last || col < first || col > last;
        bool inner = !edge && (row < first + line || row > last - line || col < first + line || col > last - line);
        // A white rim, and a grey line around it for when all is white.
        p->lens_px[row * across + col] = off > across / 2.0 ? pixel_at(p, p->shown.left + col, p->shown.top + row) : off > across / 2.0 - line ? 0x8e8e93 : off > across / 2.0 - RIM * line || (in && edge) ? 0xffffff : inner ? 0
            : pixel_at(p, p->x + col / cell - SEEN / 2, p->y + row / cell - SEEN / 2);
    }
}

static void follow(HWND window, Picker *p, int x, int y) {
    p->x = x < 0 ? 0 : x >= p->wide ? p->wide - 1 : x;
    p->y = y < 0 ? 0 : y >= p->tall ? p->tall - 1 : y;
    InvalidateRect(window, &p->shown, FALSE);
    p->shown = lens_place(p);
    InvalidateRect(window, &p->shown, FALSE);
}

static void take(HWND window, Picker *p, bool it) {
    p->rgb = it ? (int64_t)pixel_at(p, p->x, p->y) : GAVE_UP;
    DestroyWindow(window);
}

static LRESULT CALLBACK picker_does(HWND window, UINT message, WPARAM w, LPARAM l) {
    Picker *p = (Picker *)GetWindowLongPtrW(window, GWLP_USERDATA);
    if (!p) return DefWindowProcW(window, message, w, l);
    int x = (short)LOWORD(l), y = (short)HIWORD(l);
    switch (message) {
        case WM_MOUSEMOVE: if (x != p->x || y != p->y) follow(window, p, x, y); return 0;
        case WM_LBUTTONDOWN: follow(window, p, x, y); take(window, p, true); return 0;
        case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_CLOSE: case WM_DISPLAYCHANGE: take(window, p, false); return 0;
        case WM_ACTIVATE:
            if (LOWORD(w)) p->active = true;
            else if (p->active) PostMessageW(window, WM_CLOSE, 0, 0);
            return 0;
        // The arrow keys move the pointer by one pixel, or ten with Shift, and Return takes the color.
        case WM_KEYDOWN: {
            int by = GetAsyncKeyState(VK_SHIFT) < 0 ? 10 : 1;
            int to_x = w == VK_LEFT ? -by : w == VK_RIGHT ? by : 0, to_y = w == VK_UP ? -by : w == VK_DOWN ? by : 0;
            if (w == VK_ESCAPE) take(window, p, false);
            else if (w == VK_RETURN || w == VK_SPACE) take(window, p, true);
            else if (to_x || to_y) { follow(window, p, p->x + to_x, p->y + to_y); SetCursorPos(p->x + p->left, p->y + p->top); }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT paint;
            HDC to = BeginPaint(window, &paint);
            RECT r = paint.rcPaint;
            draw_lens(p);
            GdiFlush();
            // Around the magnifier first, so that it does not flicker.
            ExcludeClipRect(to, p->shown.left, p->shown.top, p->shown.right, p->shown.bottom);
            BitBlt(to, r.left, r.top, r.right - r.left, r.bottom - r.top, p->shot, r.left, r.top, SRCCOPY);
            SelectClipRgn(to, NULL);
            BitBlt(to, p->shown.left, p->shown.top, p->across, p->across, p->lens, 0, 0, SRCCOPY);
            EndPaint(window, &paint);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        // It has the pixels of all displays as they are, whatever each of them scales by.
        case WM_DPICHANGED: return 0;
        case WM_DESTROY: SetWindowLongPtrW(window, GWLP_USERDATA, 0); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(window, message, w, l);
}

// Windows may leave the keyboard with the app that was behind the palette. Its keys come to the picker all the same, and to no other app.
static _Thread_local HWND picker_window;
static LRESULT CALLBACK picker_hears(int code, WPARAM message, LPARAM key) {
    WORD k = (WORD)((KBDLLHOOKSTRUCT *)key)->vkCode;
    bool ours = k == VK_ESCAPE || k == VK_RETURN || k == VK_SPACE || (k >= VK_LEFT && k <= VK_DOWN);
    if (code != HC_ACTION || !ours || (message != WM_KEYDOWN && message != WM_SYSKEYDOWN)) return CallNextHookEx(NULL, code, message, key);
    PostMessageW(picker_window, WM_KEYDOWN, k, 0);
    return 1;
}

static bool is_shown(HWND window) {
    DWORD cloaked = 0;
    return window && IsWindowVisible(window) && !IsIconic(window) && (FAILED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) || !cloaked);
}

static bool photograph(Picker *p) {
    p->left = GetSystemMetrics(SM_XVIRTUALSCREEN), p->top = GetSystemMetrics(SM_YVIRTUALSCREEN), p->wide = GetSystemMetrics(SM_CXVIRTUALSCREEN), p->tall = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    p->shot = canvas(&p->shot_map, &p->shot_px, p->wide, p->tall);
    p->lens = canvas(&p->lens_map, &p->lens_px, p->across, p->across);
    HDC screen = GetDC(NULL);
    bool ok = screen && p->shot_map && p->lens_map && BitBlt(p->shot, 0, 0, p->wide, p->tall, screen, p->left, p->top, SRCCOPY);
    if (screen) ReleaseDC(NULL, screen);
    GdiFlush();
    return ok;
}

static void *pick_work(void *palette) {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Picker p = { .rgb = GAVE_UP };
    double scale = GetDpiForSystem() / 96.0;
    p.cell = (int)(CELL * scale + 0.5), p.line = (int)(scale + 0.25), p.away = (int)(AWAY * scale), p.across = SEEN * p.cell;
    // The palette is on its way out, and no part of what is to be seen.
    for (int i = 0; i < 60 && is_shown(palette); i++) Sleep(10);
    DwmFlush(), DwmFlush();
    if (photograph(&p)) {
        WNDCLASSW kind = { .lpfnWndProc = picker_does, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"BloodcastPicker", .hCursor = LoadCursorW(NULL, IDC_CROSS) };
        RegisterClassW(&kind);
        HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kind.lpszClassName, L"", WS_POPUP, p.left, p.top, p.wide, p.tall, NULL, NULL, kind.hInstance, NULL);
        if (window) {
            POINT at;
            MSG m;
            GetCursorPos(&at);
            SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)&p);
            follow(window, &p, at.x - p.left, at.y - p.top);
            SetWindowPos(window, HWND_TOPMOST, p.left, p.top, p.wide, p.tall, SWP_SHOWWINDOW);
            SetForegroundWindow(window);
            picker_window = window;
            HHOOK keys = SetWindowsHookExW(WH_KEYBOARD_LL, picker_hears, NULL, 0);
            while (GetMessageW(&m, NULL, 0, 0) > 0) DispatchMessageW(&m);
            if (keys) UnhookWindowsHookEx(keys);
        }
    }
    if (p.shot) DeleteDC(p.shot);
    if (p.lens) DeleteDC(p.lens);
    if (p.shot_map) DeleteObject(p.shot_map);
    if (p.lens_map) DeleteObject(p.lens_map);
    on_main(chosen, (void *)(intptr_t)p.rgb);
    return NULL;
}

uint64_t bloodcast_pick_color(void) {
    if (!picking) picking = beside(pick_work, bc_palette());
    return picking;
}

// The color that was chosen since the last call as 0xRRGGBB, -1 when the user gave up, or -2.
int64_t bloodcast_picked_color(void) {
    hear();
    int64_t rgb = picked;
    picked = NOTHING_NEW;
    return rgb;
}

// --- A picture that an extension keeps, on the clipboard

// The bytes of it: the folder that is the extension's own, a line feed and the name in it, see kept_picture.inc. Neither a link nor a file with
// another name elsewhere leads out of the folder.
static uint8_t *kept_bytes(const uint8_t *name, size_t len, size_t *size) {
    char *path = strndup((const char *)name, len), *split = path ? strchr(path, '\n') : NULL;
    uint8_t *all = NULL;
    if (split && split[1] && !strpbrk(split + 1, "\\:")) {
        *split = 0;
        wchar_t *folder = disk_path(path);
        HANDLE file = folder && disk_folder(folder) ? disk_open_below(folder, split + 1) : INVALID_HANDLE_VALUE;
        BY_HANDLE_FILE_INFORMATION about;
        if (file != INVALID_HANDLE_VALUE && (!GetFileInformationByHandle(file, &about) || about.nNumberOfLinks != 1)) CloseHandle(file);
        else all = disk_read(file, 4 << 20, size, NULL);
        free(folder);
    }
    free(path);
    return all;
}

static UINT picture_format(const uint8_t *b, size_t len) {
    if (len < 33) return 0;
    if (!memcmp(b, "\211PNG\r\n\032\n", 8)) return RegisterClipboardFormatW(L"PNG");
    if (!memcmp(b, "\377\330\377", 3)) return RegisterClipboardFormatW(L"JFIF");
    if (!memcmp(b, "GIF87a", 6) || !memcmp(b, "GIF89a", 6)) return RegisterClipboardFormatW(L"GIF");
    return !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WEBP", 4) ? RegisterClipboardFormatW(L"image/webp") : 0;
}

static HGLOBAL in_global(const void *bytes, size_t len) {
    HGLOBAL all = GlobalAlloc(GMEM_MOVEABLE, len);
    void *at = all ? GlobalLock(all) : NULL;
    if (!at) return NULL;
    memcpy(at, bytes, len);
    GlobalUnlock(all);
    return all;
}

// What every app takes: the picture as it is drawn, with the lowest row first.
static HGLOBAL as_dib(IWICFormatConverter *from, UINT wide, UINT tall) {
    size_t row = (size_t)wide * 4, size = row * tall;
    HGLOBAL all = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(BITMAPV5HEADER) + size);
    uint8_t *at = all ? GlobalLock(all) : NULL, *px = at ? malloc(size) : NULL;
    bool ok = px && SUCCEEDED(IWICFormatConverter_CopyPixels(from, NULL, (UINT)row, (UINT)size, px));
    if (ok) {
        *(BITMAPV5HEADER *)at = (BITMAPV5HEADER){ .bV5Size = sizeof(BITMAPV5HEADER), .bV5Width = (LONG)wide, .bV5Height = (LONG)tall, .bV5Planes = 1, .bV5BitCount = 32, .bV5Compression = BI_BITFIELDS, .bV5SizeImage = (DWORD)size,
            .bV5RedMask = 0xff0000, .bV5GreenMask = 0xff00, .bV5BlueMask = 0xff, .bV5AlphaMask = 0xff000000, .bV5CSType = LCS_sRGB, .bV5Intent = LCS_GM_IMAGES };
        for (UINT i = 0; i < tall; i++) memcpy(at + sizeof(BITMAPV5HEADER) + row * i, px + row * (tall - 1 - i), row);
    }
    free(px);
    if (at) GlobalUnlock(all);
    if (!ok && all) GlobalFree(all), all = NULL;
    return all;
}

static HGLOBAL as_png(IWICImagingFactory *wic, IWICFormatConverter *from, UINT wide, UINT tall) {
    IStream *to = NULL;
    IWICBitmapEncoder *png = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    HGLOBAL all = NULL, own = NULL;
    WICPixelFormatGUID kind = GUID_WICPixelFormat32bppBGRA;
    STATSTG about;
    if (SUCCEEDED(CreateStreamOnHGlobal(NULL, TRUE, &to)) && SUCCEEDED(IWICImagingFactory_CreateEncoder(wic, &GUID_ContainerFormatPng, NULL, &png)) && SUCCEEDED(IWICBitmapEncoder_Initialize(png, to, WICBitmapEncoderNoCache))
        && SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(png, &frame, NULL)) && SUCCEEDED(IWICBitmapFrameEncode_Initialize(frame, NULL)) && SUCCEEDED(IWICBitmapFrameEncode_SetSize(frame, wide, tall)) && SUCCEEDED(IWICBitmapFrameEncode_SetPixelFormat(frame, &kind))
        && SUCCEEDED(IWICBitmapFrameEncode_WriteSource(frame, (IWICBitmapSource *)from, NULL)) && SUCCEEDED(IWICBitmapFrameEncode_Commit(frame)) && SUCCEEDED(IWICBitmapEncoder_Commit(png))
        && SUCCEEDED(IStream_Stat(to, &about, STATFLAG_NONAME)) && SUCCEEDED(GetHGlobalFromStream(to, &own))) {
        all = in_global(GlobalLock(own), (size_t)about.cbSize.QuadPart);
        GlobalUnlock(own);
    }
    if (frame) IWICBitmapFrameEncode_Release(frame);
    if (png) IWICBitmapEncoder_Release(png);
    if (to) IStream_Release(to);
    return all;
}

static bool open_clipboard(void) {
    prick_up();
    for (int i = 0; i < 20; i++, Sleep(10)) if (OpenClipboard(ear.window)) return true;
    return false;
}

static bool put(UINT format, HGLOBAL *all) {
    if (!*all || !SetClipboardData(format, *all)) return false;
    *all = NULL;
    return true;
}

// Puts a picture that an extension keeps on the clipboard. It goes as what it is, so that what moves goes on moving, and as a PNG and a plain
// picture for all apps that know nothing else. Returns 0, with nothing changed, when it is none.
uint64_t bloodcast_kept_copy(const uint8_t *name, size_t len) {
    size_t size = 0;
    uint8_t *bytes = kept_bytes(name, len, &size);
    UINT kind = bytes ? picture_format(bytes, size) : 0, png = RegisterClipboardFormatW(L"PNG"), wide = 0, tall = 0;
    HRESULT began = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    IWICImagingFactory *wic = NULL;
    IWICStream *in = NULL;
    IWICBitmapDecoder *read = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICFormatConverter *plain = NULL;
    HGLOBAL own = NULL, dib = NULL, other = NULL;
    bool copied = false;
    // One that claims to be endless must not fill the memory.
    if (kind && SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&wic)) && SUCCEEDED(IWICImagingFactory_CreateStream(wic, &in)) && SUCCEEDED(IWICStream_InitializeFromMemory(in, bytes, (DWORD)size))
        && SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(wic, (IStream *)in, NULL, WICDecodeMetadataCacheOnDemand, &read)) && SUCCEEDED(IWICBitmapDecoder_GetFrame(read, 0, &frame)) && SUCCEEDED(IWICBitmapFrameDecode_GetSize(frame, &wide, &tall))
        && wide && tall && (uint64_t)wide * tall <= 40000000 && SUCCEEDED(IWICImagingFactory_CreateFormatConverter(wic, &plain))
        && SUCCEEDED(IWICFormatConverter_Initialize(plain, (IWICBitmapSource *)frame, &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))) {
        own = in_global(bytes, size), dib = as_dib(plain, wide, tall);
        if (kind != png) other = as_png(wic, plain, wide, tall);
        if (own && dib && (other || kind == png) && open_clipboard()) {
            copied = EmptyClipboard() && put(kind, &own);
            if (copied && kind != png) put(png, &other);
            if (copied) put(CF_DIBV5, &dib);
            CloseClipboard();
        }
    }
    if (own) GlobalFree(own);
    if (dib) GlobalFree(dib);
    if (other) GlobalFree(other);
    if (plain) IWICFormatConverter_Release(plain);
    if (frame) IWICBitmapFrameDecode_Release(frame);
    if (read) IWICBitmapDecoder_Release(read);
    if (in) IWICStream_Release(in);
    if (wic) IWICImagingFactory_Release(wic);
    if (SUCCEEDED(began)) CoUninitialize();
    free(bytes);
    return copied;
}
