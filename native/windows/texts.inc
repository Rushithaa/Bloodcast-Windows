// The text in pictures, read on this computer by Windows.Media.Ocr. Part of clipboard.c.
#include <roapi.h>
#include <winstring.h>
#include <windows.foundation.h>
#include <windows.globalization.h>
#include <windows.graphics.imaging.h>
#include <windows.media.ocr.h>
#include <windows.security.cryptography.h>
#include <windows.storage.streams.h>

typedef __x_ABI_CWindows_CMedia_COcr_CIOcrEngine Engine;
typedef __x_ABI_CWindows_CMedia_COcr_CIOcrEngineStatics Engines;

// No library of the SDK has these.
static const IID engines_iid = { 0x5bffa85a, 0x3384, 0x3540, { 0x99, 0x40, 0x69, 0x91, 0x20, 0xd4, 0x28, 0xa8 } };
static const IID bitmaps_iid = { 0xdf0385db, 0x672f, 0x4a9d, { 0x80, 0x6e, 0xc2, 0x44, 0x2f, 0x34, 0x3e, 0x86 } };
static const IID buffers_iid = { 0x320b7e22, 0x3cb0, 0x4cdf, { 0x86, 0x63, 0x1d, 0x28, 0x91, 0x00, 0x65, 0xeb } };

// A run that is no process, for `bloodcast_run_read` and the rest: whoever keeps the runs has these. Each is the number of a new one, or 0,
// and its end, from any thread, with all that it printed and a code, 0 when it went well. Without them no picture can be read.
#ifndef HAS_RUNS
__attribute__((weak)) uint64_t bc_run_begin(void) { return 0; }
__attribute__((weak)) void bc_run_end(uint64_t run, const void *printed, size_t len, uint32_t code) { (void)run, (void)printed, (void)len, (void)code; }
#endif

// As long as on other systems.
enum { MOST_WORDS = 6000, LEAST_SIDE = 48, LARGE_ENOUGH = 800, OCR_MAY_TAKE = 60000, SLOW_START = 3000 };

// Something that the system makes by name, or NULL.
static void *factory(const wchar_t *name, const IID *iid) {
    HSTRING_HEADER head;
    HSTRING is;
    void *out = NULL;
    if (FAILED(WindowsCreateStringReference(name, (UINT32)wcslen(name), &head, &is)) || FAILED(RoGetActivationFactory(is, iid, &out))) return NULL;
    return out;
}

// What reads the user's languages, or else any that is installed. NULL when there is none.
static Engine *engine(UINT *most) {
    Engines *all = factory(RuntimeClass_Windows_Media_Ocr_OcrEngine, &engines_iid);
    Engine *out = NULL;
    *most = 0;
    if (!all) return NULL;
    __x_ABI_CWindows_CMedia_COcr_CIOcrEngineStatics_get_MaxImageDimension(all, most);
    if (FAILED(__x_ABI_CWindows_CMedia_COcr_CIOcrEngineStatics_TryCreateFromUserProfileLanguages(all, &out)) || !out) {
        __FIVectorView_1_Windows__CGlobalization__CLanguage *there = NULL;
        __x_ABI_CWindows_CGlobalization_CILanguage *first = NULL;
        out = NULL;
        if (SUCCEEDED(__x_ABI_CWindows_CMedia_COcr_CIOcrEngineStatics_get_AvailableRecognizerLanguages(all, &there)) && there && SUCCEEDED(__FIVectorView_1_Windows__CGlobalization__CLanguage_GetAt(there, 0, &first)) && first)
            __x_ABI_CWindows_CMedia_COcr_CIOcrEngineStatics_TryCreateFromLanguage(all, first, &out);
        LET_GO(first);
        LET_GO(there);
    }
    LET_GO(all);
    return out;
}

static __x_ABI_CWindows_CGraphics_CImaging_CISoftwareBitmap *bitmap_for(const uint8_t *dots, UINT w, UINT h) {
    __x_ABI_CWindows_CSecurity_CCryptography_CICryptographicBufferStatics *buffers = factory(RuntimeClass_Windows_Security_Cryptography_CryptographicBuffer, &buffers_iid);
    __x_ABI_CWindows_CGraphics_CImaging_CISoftwareBitmapStatics *bitmaps = factory(RuntimeClass_Windows_Graphics_Imaging_SoftwareBitmap, &bitmaps_iid);
    __x_ABI_CWindows_CStorage_CStreams_CIBuffer *bytes = NULL;
    __x_ABI_CWindows_CGraphics_CImaging_CISoftwareBitmap *out = NULL;
    if (buffers && bitmaps && SUCCEEDED(__x_ABI_CWindows_CSecurity_CCryptography_CICryptographicBufferStatics_CreateFromByteArray(buffers, w * h * 4, (BYTE *)dots, &bytes)))
        __x_ABI_CWindows_CGraphics_CImaging_CISoftwareBitmapStatics_CreateCopyFromBuffer(bitmaps, bytes, BitmapPixelFormat_Bgra8, (INT32)w, (INT32)h, &out);
    LET_GO(bytes);
    LET_GO(bitmaps);
    LET_GO(buffers);
    return out;
}

static void add_lines(__x_ABI_CWindows_CMedia_COcr_CIOcrResult *result, Bytes *out) {
    __FIVectorView_1_Windows__CMedia__COcr__COcrLine *lines = NULL;
    UINT32 n = 0;
    if (SUCCEEDED(__x_ABI_CWindows_CMedia_COcr_CIOcrResult_get_Lines(result, &lines)) && lines) __FIVectorView_1_Windows__CMedia__COcr__COcrLine_get_Size(lines, &n);
    for (UINT32 i = 0; i < n; i++) {
        __x_ABI_CWindows_CMedia_COcr_CIOcrLine *line = NULL;
        HSTRING words = NULL;
        size_t len;
        if (SUCCEEDED(__FIVectorView_1_Windows__CMedia__COcr__COcrLine_GetAt(lines, i, &line)) && SUCCEEDED(__x_ABI_CWindows_CMedia_COcr_CIOcrLine_get_Text(line, &words))) {
            char *text = bc_utf8(WindowsGetStringRawBuffer(words, NULL), &len);
            if (text) add_bytes(out, text, len), add_bytes(out, "\n", 1);
            free(text);
        }
        WindowsDeleteString(words);
        LET_GO(line);
    }
    LET_GO(lines);
}

// Dots, to free, as the engine reads them best: on white, with some room around a small picture, and twice as large when it is not large.
static uint8_t *readable(uint8_t *dots, UINT *w, UINT *h, UINT most) {
    whiten(dots, dots, (size_t)*w * *h);
    UINT by = (*w > *h ? *w : *h) <= LARGE_ENOUGH ? 2 : 1, wide = *w * by, tall = *h * by;
    UINT full_w = wide < LEAST_SIDE ? LEAST_SIDE : wide, full_h = tall < LEAST_SIDE ? LEAST_SIDE : tall;
    if ((by == 1 && full_w == *w && full_h == *h) || full_w > most || full_h > most) return dots;
    uint8_t *out = malloc((size_t)full_w * full_h * 4);
    if (!out) return dots;
    memset(out, 255, (size_t)full_w * full_h * 4);
    for (UINT y = 0; y < tall; y++) for (UINT x = 0; x < wide; x++) memcpy(out + ((size_t)y * full_w + x) * 4, dots + ((size_t)(y / by) * *w + x / by) * 4, 4);
    free(dots);
    *w = full_w, *h = full_h;
    return out;
}

// Adds each line of the text in a picture. Returns false when it can't be read. On a thread that has COM.
static bool read_dots(const uint8_t *bytes, size_t len, Bytes *out) {
    typedef __FIAsyncOperation_1_Windows__CMedia__COcr__COcrResult Reading;
    UINT most, w, h;
    Engine *reader = engine(&most);
    uint8_t *dots = reader ? dots_of(bytes, len, most, &w, &h) : NULL;
    if (dots) dots = readable(dots, &w, &h, most);
    __x_ABI_CWindows_CGraphics_CImaging_CISoftwareBitmap *bitmap = dots ? bitmap_for(dots, w, h) : NULL;
    free(dots);
    Reading *under_way = NULL;
    IAsyncInfo *about = NULL;
    __x_ABI_CWindows_CMedia_COcr_CIOcrResult *result = NULL;
    AsyncStatus how = Started;
    if (bitmap && SUCCEEDED(__x_ABI_CWindows_CMedia_COcr_CIOcrEngine_RecognizeAsync(reader, bitmap, &under_way)) && under_way) __FIAsyncOperation_1_Windows__CMedia__COcr__COcrResult_QueryInterface(under_way, &IID_IAsyncInfo, (void **)&about);
    for (ULONGLONG until = GetTickCount64() + OCR_MAY_TAKE; about && SUCCEEDED(about->lpVtbl->get_Status(about, &how)) && how == Started && GetTickCount64() < until;) Sleep(5);
    bool ok = about && how == Completed && SUCCEEDED(__FIAsyncOperation_1_Windows__CMedia__COcr__COcrResult_GetResults(under_way, &result)) && result;
    if (ok) add_lines(result, out);
    LET_GO(result); LET_GO(about); LET_GO(under_way); LET_GO(bitmap); LET_GO(reader);
    return ok;
}

// --- One picture

typedef struct { uint64_t run; wchar_t *path; uint8_t *bytes; size_t len; } OnePicture;

static DWORD WINAPI read_one(void *data) {
    OnePicture *p = data;
    bool com = SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED));
    Bytes text = {};
    if (p->path) p->bytes = bytes_of_file(p->path, MOST_BYTES * 2, &p->len);
    bool ok = p->bytes && read_dots(p->bytes, p->len, &text);
    bc_run_end(p->run, text.data ? text.data : "", text.len, !ok);
    wake();
    free(text.data), free(p->path), free(p->bytes), free(p);
    if (com) RoUninitialize();
    return 0;
}

// Reads the text in the picture at `path`, or with none in the copied picture `id`, for `bloodcast_run_read`. Returns the
// number of the run, or 0 when the picture is gone. What was copied never reaches the disk.
uint64_t bloodcast_read_picture(uint64_t id, const uint8_t *path, size_t len) {
    OnePicture *p = calloc(1, sizeof *p);
    size_t size = 0;
    const uint8_t *bytes = len ? NULL : bloodcast_picture(id, &size);
    if (!p) return 0;
    if (len) p->path = bc_wide_path(path, len);
    else if (bytes && (p->bytes = malloc(size))) memcpy(p->bytes, bytes, p->len = size);
    bool there = p->path ? GetFileAttributesW(p->path) != INVALID_FILE_ATTRIBUTES : p->bytes != NULL;
    uint64_t run = p->run = there ? bc_run_begin() : 0;
    if (run && begin_thread(read_one, p)) return run;
    if (run) bc_run_end(run, "", 0, 1);
    free(p->path), free(p->bytes), free(p);
    return run;
}

// --- Screenshots

#ifndef TEXTS_FOLDER
#define TEXTS_FOLDER L"Bloodcast"
#endif

typedef struct { char *path, *text; int64_t changed; } Known;
static struct {
    SRWLOCK lock;
    Known *all;
    size_t count, room;
    bool loaded, reading;
    // How often they were forgotten. What is read for one before that goes nowhere.
    unsigned forgotten;
} known = { .lock = SRWLOCK_INIT };
static _Atomic uint64_t unread;
static _Atomic ULONGLONG first_since;

// When a file was changed, in seconds since 1970, or -1 when it is gone.
static int64_t changed_at(const char *path) {
    wchar_t *wide = bc_wide_path(path, strlen(path));
    WIN32_FILE_ATTRIBUTE_DATA about;
    bool there = wide && GetFileAttributesExW(wide, GetFileExInfoStandard, &about);
    free(wide);
    return there ? (((int64_t)about.ftLastWriteTime.dwHighDateTime << 32 | about.ftLastWriteTime.dwLowDateTime) - 116444736000000000) / 10000000 : -1;
}

// Where the texts are kept between starts, to free. Only the user can read it.
static wchar_t *texts_path(bool make) {
    wchar_t *base = NULL, *out = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &base))) {
        size_t size = wcslen(base) + wcslen(TEXTS_FOLDER) + 20;
        if ((out = calloc(size, sizeof *out))) {
            swprintf(out, size, L"%ls\\%ls", base, TEXTS_FOLDER);
            if (make) CreateDirectoryW(out, NULL);
            wcscat_s(out, size, L"\\screenshots.tsv");
        }
    }
    CoTaskMemFree(base);
    return out;
}

static Known *known_at(const char *path) {
    for (size_t i = 0; i < known.count; i++) if (!_stricmp(known.all[i].path, path)) return &known.all[i];
    return NULL;
}

static void know(const char *path, int64_t changed, const char *text) {
    Known *k = known_at(path);
    if (!k && known.count == known.room) {
        Known *more = realloc(known.all, (known.room * 2 + 64) * sizeof *more);
        if (!more) return;
        known.all = more, known.room = known.room * 2 + 64;
    }
    if (!k) *(k = &known.all[known.count++]) = (Known){ .path = _strdup(path) };
    free(k->text);
    k->text = _strdup(text);
    k->changed = changed;
}

static void save_texts(void) {
    Bytes all = {};
    char number[32];
    for (size_t i = 0; i < known.count; i++) {
        int n = snprintf(number, sizeof number, "%lld:", known.all[i].changed);
        add_bytes(&all, number, (size_t)n), add_bytes(&all, known.all[i].path, strlen(known.all[i].path)), add_bytes(&all, "\t", 1);
        add_bytes(&all, known.all[i].text, strlen(known.all[i].text)), add_bytes(&all, "\n", 1);
    }
    wchar_t *path = texts_path(true);
    if (path) write_mine(path, all.data ? all.data : "", all.len);
    free(path), free(all.data);
}

// Those of files that changed or went are left out: what was in a screenshot goes with it.
static void load_texts(void) {
    if (known.loaded) return;
    known.loaded = true;
    size_t len;
    wchar_t *path = texts_path(false);
    char *all = path ? (char *)bytes_of_file(path, MOST_BYTES, &len) : NULL, *rest = NULL;
    bool dropped = false;
    for (char *line = all ? strtok_s(all, "\n", &rest) : NULL; line; line = strtok_s(NULL, "\n", &rest)) {
        char *of = strchr(line, ':'), *text = strchr(line, '\t');
        if (!of || !text || of > text) continue;
        *text = 0;
        int64_t changed = _strtoi64(line, NULL, 10);
        if (changed_at(of + 1) == changed) know(of + 1, changed, text + 1);
        else dropped = true;
    }
    if (dropped) save_texts();
    free(path), free(all);
}

// The text in the screenshot at `path`, to free, or NULL when it was not read since it was `changed`, in seconds since 1970.
char *bloodcast_text_in(const char *path, int64_t changed) {
    AcquireSRWLockExclusive(&known.lock);
    load_texts();
    Known *k = known_at(path);
    char *text = k && k->changed == changed ? _strdup(k->text) : NULL;
    ReleaseSRWLockExclusive(&known.lock);
    return text;
}

// Everything on one line, and not too much.
static void one_line(Bytes *text) {
    size_t n = 0, i = 0;
    for (; i < text->len && n < MOST_WORDS; i++) {
        bool gap = (uint8_t)text->data[i] <= ' ';
        if (!gap || (n && text->data[n - 1] != ' ')) text->data[n++] = gap ? ' ' : text->data[i];
    }
    // Not in the middle of a character.
    if (i < text->len && ((uint8_t)text->data[i] & 0xC0) == 0x80) {
        while (n && ((uint8_t)text->data[n - 1] & 0xC0) == 0x80) n--;
        if (n) n--;
    }
    if (text->data) text->data[text->len = n] = 0;
}

typedef struct { char **paths; unsigned since; } Task;

static DWORD WINAPI read_each(void *data) {
    Task *task = data;
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
    bool com = SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED)), wanted = true;
    int done = 0;
    for (char **path = task->paths; wanted && *path; path++) {
        int64_t changed = changed_at(*path);
        wchar_t *wide = bc_wide_path(*path, strlen(*path));
        size_t len = 0;
        uint8_t *bytes = wide && changed >= 0 ? bytes_of_file(wide, MOST_BYTES * 2, &len) : NULL;
        Bytes text = {};
        if (bytes) read_dots(bytes, len, &text);
        one_line(&text);
        AcquireSRWLockExclusive(&known.lock);
        wanted = known.forgotten == task->since;
        // One that can't be read is not tried again and again.
        if (wanted && changed >= 0 && changed_at(*path) == changed) {
            know(*path, changed, text.data ? text.data : "");
            // Quitting halfway must not cost all of it.
            if (++done % 25 == 0) save_texts();
        }
        ReleaseSRWLockExclusive(&known.lock);
        free(text.data), free(bytes), free(wide);
        first_since = 0;
        if (wanted && unread) unread--;
        wake();
    }
    AcquireSRWLockExclusive(&known.lock);
    if (done && known.forgotten == task->since) save_texts();
    known.reading = false;
    unread = 0;
    ReleaseSRWLockExclusive(&known.lock);
    wake();
    for (char **path = task->paths; *path; path++) free(*path);
    free(task->paths), free(task);
    if (com) RoUninitialize();
    return 0;
}

// Has the texts of the screenshots at `paths` read, one after the other. NULL ends them. They and the list are freed.
void bloodcast_read_texts(char **paths) {
    AcquireSRWLockExclusive(&known.lock);
    Task *task = known.reading ? NULL : malloc(sizeof *task);
    if (task) {
        load_texts();
        *task = (Task){ paths, known.forgotten };
        uint64_t n = 0;
        while (paths[n]) n++;
        unread = n;
        first_since = n ? GetTickCount64() : 0;
        known.reading = begin_thread(read_each, task);
        if (!known.reading) unread = 0, first_since = 0;
    }
    bool ok = task && known.reading;
    ReleaseSRWLockExclusive(&known.lock);
    if (ok) return;
    for (char **path = paths; *path; path++) free(*path);
    free(paths), free(task);
}

// How many screenshots are still to be read.
uint64_t bloodcast_texts_unread(void) { return unread; }

static _Atomic int has_engine;
static DWORD WINAPI look_for_engine(void *unused) {
    (void)unused;
    bool com = SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED));
    UINT most;
    Engine *one = engine(&most);
    has_engine = one ? 1 : 2;
    LET_GO(one);
    if (com) RoUninitialize();
    wake();
    return 0;
}

// Whether the first one takes long: 1, or 2 when no language of this Windows has text recognition.
uint64_t bloodcast_texts_state(void) {
    static ULONGLONG asked;
    ULONGLONG now = GetTickCount64(), since = first_since;
    // One may be installed while Bloodcast runs.
    if (has_engine != 1 && (!asked || now - asked > 10000)) {
        asked = now;
        begin_thread(look_for_engine, NULL);
    }
    return has_engine == 2 ? 2 : since && now - since > SLOW_START;
}

// Stops reading, and forgets every text, also on disk.
void bloodcast_texts_forget(void) {
    AcquireSRWLockExclusive(&known.lock);
    known.forgotten++;
    for (size_t i = 0; i < known.count; i++) free(known.all[i].path), free(known.all[i].text);
    known.count = 0;
    known.loaded = true;
    wchar_t *path = texts_path(false);
    if (path) delete_mine(path);
    free(path);
    ReleaseSRWLockExclusive(&known.lock);
}
