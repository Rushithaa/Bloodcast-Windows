// Files and apps: finding them, what they are, opening, revealing and trashing them, and dragging them out of the
// search. Also how dates are written, and what words mean.
#include "host.h"
#include <ctype.h>
#include <locale.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <wctype.h>
#include <ole2.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <searchapi.h>
#include <oledb.h>
#include <msdasc.h>
#include <filter.h>
#include <filterr.h>
#include <initguid.h>
#include <propkey.h>

DEFINE_GUID(kSearchManager, 0x7D096C5F, 0xAC08, 0x4F1F, 0xBE, 0xB7, 0x5C, 0x22, 0xC5, 0x17, 0xCE, 0x39);
DEFINE_GUID(kISearchManager, 0xAB310581, 0xAC80, 0x11D1, 0x8D, 0xF3, 0x00, 0xC0, 0x4F, 0xB6, 0xEF, 0x69);
DEFINE_GUID(kDataInitialize, 0x2206CDB0, 0x19C1, 0x11D1, 0x89, 0xE0, 0x00, 0xC0, 0x4F, 0xD7, 0xA8, 0x29);
DEFINE_GUID(kIDataInitialize, 0x2206CCB1, 0x19C1, 0x11D1, 0x89, 0xE0, 0x00, 0xC0, 0x4F, 0xD7, 0xA8, 0x29);
DEFINE_GUID(kDBInitialize, 0x0C733A8B, 0x2A1C, 0x11CE, 0xAD, 0xE5, 0x00, 0xAA, 0x00, 0x44, 0x77, 0x3D);
DEFINE_GUID(kCreateSession, 0x0C733A5D, 0x2A1C, 0x11CE, 0xAD, 0xE5, 0x00, 0xAA, 0x00, 0x44, 0x77, 0x3D);
DEFINE_GUID(kCreateCommand, 0x0C733A1D, 0x2A1C, 0x11CE, 0xAD, 0xE5, 0x00, 0xAA, 0x00, 0x44, 0x77, 0x3D);
DEFINE_GUID(kCommandText, 0x0C733A27, 0x2A1C, 0x11CE, 0xAD, 0xE5, 0x00, 0xAA, 0x00, 0x44, 0x77, 0x3D);
DEFINE_GUID(kRowset, 0x0C733A7C, 0x2A1C, 0x11CE, 0xAD, 0xE5, 0x00, 0xAA, 0x00, 0x44, 0x77, 0x3D);
DEFINE_GUID(kAccessor, 0x0C733A8C, 0x2A1C, 0x11CE, 0xAD, 0xE5, 0x00, 0xAA, 0x00, 0x44, 0x77, 0x3D);
DEFINE_GUID(kDefaultDialect, 0xC8B521FB, 0x5CF3, 0x11CE, 0xAD, 0xE5, 0x00, 0xAA, 0x00, 0x44, 0x77, 0x3D);

// What other files of native/windows may have. Without them runs are numbered here and a late failure is not told,
// screenshots are found by name and day only, and a copied picture cannot be dragged.
__attribute__((weak)) uint64_t bc_next_run(void) { static volatile LONG64 last = 1ll << 40; return (uint64_t)InterlockedIncrement64(&last); }
__attribute__((weak)) void bc_note_failure(uint64_t run, int code) { }
/// The text in the screenshot at `path`, to free, or NULL as long as nobody has read it.
__attribute__((weak)) char *bc_text_in(const char *path, int64_t changed) { return NULL; }
/// Has those of `paths` that were not read yet read. NULL ends the list; takes it over.
__attribute__((weak)) void bc_read_texts(char **paths) { for (size_t i = 0; paths[i]; i++) free(paths[i]); free(paths); }
/// The copied picture `id`, which stays where it is, or NULL.
__attribute__((weak)) const uint8_t *bloodcast_picture(uint64_t id, size_t *len);

// --- Text

typedef struct { char *data; size_t len, cap; } Text;

static void *need(void *p) { if (!p) abort(); return p; }

static void add_bytes(Text *t, const void *bytes, size_t n) {
    if (t->len + n + 1 > t->cap) {
        t->cap = (t->len + n + 1) * 2;
        t->data = need(realloc(t->data, t->cap));
    }
    memcpy(t->data + t->len, bytes, n);
    t->data[t->len += n] = 0;
}
static void add(Text *t, const char *text) { add_bytes(t, text, strlen(text)); }

__attribute__((format(printf, 2, 3))) static void addf(Text *t, const char *format, ...) {
    va_list args, again;
    va_start(args, format);
    va_copy(again, args);
    int n = vsnprintf(NULL, 0, format, args);
    char *out = need(malloc((size_t)n + 1));
    vsnprintf(out, (size_t)n + 1, format, again);
    add_bytes(t, out, (size_t)n);
    free(out);
    va_end(args), va_end(again);
}

static char *text_of(const void *bytes, size_t len) {
    char *out = need(malloc(len + 1));
    memcpy(out, bytes, len);
    out[len] = 0;
    return out;
}
static char *copy_of(const char *text) { return text_of(text, strlen(text)); }
static wchar_t *wide_copy(const wchar_t *text) { return need(_wcsdup(text)); }

// 0 when it does not fit, as on the other systems.
static uint64_t put_text(const char *text, uint8_t *out, size_t cap) {
    size_t len = text ? strlen(text) : 0;
    return len && len <= cap ? bc_give(text, len, out, cap) : 0;
}

static void one_line(char *text) { for (char *c = text; c && *c; c++) if (*c == '\t' || *c == '\n' || *c == '\r') *c = ' '; }

static bool same_path(const char *a, const char *b) {
    wchar_t *x = bc_wide_path(a, strlen(a)), *y = bc_wide_path(b, strlen(b));
    bool same = x && y && CompareStringOrdinal(x, -1, y, -1, TRUE) == CSTR_EQUAL;
    free(x), free(y);
    return same;
}

// Whether `path` is `folder` or in it, whatever the case.
static bool is_below(const char *path, const char *folder, size_t n) {
    while (n && folder[n - 1] == '/') n--;
    if (!n || strnlen(path, n) < n || (path[n] && path[n] != '/')) return false;
    if (!_strnicmp(path, folder, n)) return true;
    char *head = text_of(path, n), *base = text_of(folder, n);
    bool is = same_path(head, base);
    free(head), free(base);
    return is;
}

static bool is_drive(const char *path) { return isalpha((uint8_t)path[0]) && path[1] == ':' && (path[2] == '/' || path[2] == '\\'); }
static bool is_rooted(const char *path) { return is_drive(path) || !strncmp(path, "//", 2); }

// For the calls that take a path of any length.
static wchar_t *long_path(const char *path) {
    wchar_t *plain = bc_wide_path(path, strlen(path));
    if (!plain || !is_rooted(path)) return plain;
    // Nothing resolves these behind the prefix.
    if (wcsstr(plain, L"\\.\\") || wcsstr(plain, L"\\..") || (wcslen(plain) > 2 && !wcscmp(plain + wcslen(plain) - 2, L"\\."))) {
        DWORD room = GetFullPathNameW(plain, 0, NULL, NULL);
        wchar_t *whole = need(calloc(room + 1, sizeof *whole));
        if (room && GetFullPathNameW(plain, room, whole, NULL)) free(plain), plain = whole;
        else free(whole);
    }
    bool share = plain[0] == L'\\';
    size_t n = wcslen(plain) + 10;
    wchar_t *out = need(malloc(n * sizeof *out));
    _snwprintf_s(out, n, _TRUNCATE, L"\\\\?\\%ls%ls", share ? L"UNC" : L"", share ? plain + 1 : plain);
    free(plain);
    return out;
}

static bool is_there(const char *path) {
    wchar_t *wide = long_path(path);
    bool there = wide && GetFileAttributesW(wide) != INVALID_FILE_ATTRIBUTES;
    free(wide);
    return there;
}

// On a disk elsewhere, which may take long to answer.
static bool is_far(const char *path) {
    if (!is_drive(path)) return !strncmp(path, "//", 2);
    wchar_t root[] = { (wchar_t)path[0], L':', L'\\', 0 };
    return GetDriveTypeW(root) == DRIVE_REMOTE;
}

static char *known_folder(REFKNOWNFOLDERID id) {
    wchar_t *path = NULL;
    char *out = SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, NULL, &path)) ? bc_utf8_path(path, NULL) : NULL;
    CoTaskMemFree(path);
    return out;
}

static const char *home_dir(void) {
    static PVOID volatile home;
    if (!home) {
        char *is = known_folder(&FOLDERID_Profile);
        if (!is) is = copy_of("");
        if (InterlockedCompareExchangePointer(&home, is, NULL)) free(is);
    }
    return home;
}

static void wake(void) {
    HWND palette = bc_palette();
    if (palette) PostMessageW(palette, WM_NULL, 0, 0);
}

static void use_com(void) {
    static thread_local bool used;
    if (!used) used = true, CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
}

static int64_t unix_time(FILETIME t) { return (int64_t)(((uint64_t)t.dwHighDateTime << 32 | t.dwLowDateTime) / 10000000ull) - 11644473600ll; }
static int64_t unix_now(void) { FILETIME t; GetSystemTimeAsFileTime(&t); return unix_time(t); }
static FILETIME file_time(uint64_t ticks) { return (FILETIME){ (DWORD)ticks, (DWORD)(ticks >> 32) }; }
static SYSTEMTIME local_time(int64_t when) {
    FILETIME t = file_time((uint64_t)(when + 11644473600ll) * 10000000ull);
    SYSTEMTIME utc = {}, local = {};
    FileTimeToSystemTime(&t, &utc);
    SystemTimeToTzSpecificLocalTime(NULL, &utc, &local);
    return local;
}

// --- Questions that may take long. They are answered on a thread of their own, and the asker waits only a moment.

typedef char *(*Answer)(const char *about);
typedef struct { SRWLOCK lock; CONDITION_VARIABLE done; char *about, *answer; bool ready, left; uint64_t number; ULONGLONG since; } Question;
typedef struct { Question *q; Answer how; char *about; uint64_t number; } Asked;
static volatile LONG asking;

static DWORD WINAPI answer_it(void *arg) {
    Asked *a = arg;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    char *answer = a->how(a->about);
    CoUninitialize();
    AcquireSRWLockExclusive(&a->q->lock);
    bool mine = a->q->number == a->number, left = a->q->left;
    if (mine) {
        a->q->answer = answer, a->q->ready = true;
        WakeAllConditionVariable(&a->q->done);
    }
    ReleaseSRWLockExclusive(&a->q->lock);
    if (!mine) free(answer);
    else if (left) wake();
    free(a->about), free(a);
    InterlockedDecrement(&asking);
    return 0;
}

#define SILENT_MS 3000
static DWORD WINAPI wake_later(void *unused) { Sleep(SILENT_MS + 50); wake(); return 0; }

static bool start_thread(LPTHREAD_START_ROUTINE run, void *arg) {
    HANDLE t = CreateThread(NULL, 0, run, arg, 0, NULL);
    if (t) CloseHandle(t);
    return t != NULL;
}

// Whether the answer is there: then it goes to `answer`, to free, and the next one asks anew. The loop is woken when it comes
// later, and with `far` also once it is taken for silent.
static bool ask(Question *q, const char *about, Answer how, DWORD patience, bool remote, char **answer) {
    AcquireSRWLockExclusive(&q->lock);
    bool anew = !q->about || strcmp(q->about, about);
    if (anew) {
        if (asking >= 32) return ReleaseSRWLockExclusive(&q->lock), false;
        free(q->about), free(q->answer);
        q->about = copy_of(about), q->answer = NULL, q->ready = q->left = false, q->since = GetTickCount64();
        Asked *a = need(malloc(sizeof *a));
        *a = (Asked){ q, how, copy_of(about), ++q->number };
        InterlockedIncrement(&asking);
        if (!start_thread(answer_it, a)) {
            InterlockedDecrement(&asking);
            free(a->about), free(a), free(q->about);
            q->about = NULL;
            return ReleaseSRWLockExclusive(&q->lock), false;
        }
        ULONGLONG until = GetTickCount64() + patience;
        for (ULONGLONG now; !q->ready && (now = GetTickCount64()) < until;) SleepConditionVariableSRW(&q->done, &q->lock, (DWORD)(until - now), 0);
    }
    bool ready = q->ready;
    if (ready) {
        *answer = q->answer;
        free(q->about);
        q->about = q->answer = NULL, q->ready = false;
    } else q->left = true;
    ReleaseSRWLockExclusive(&q->lock);
    if (!ready && anew && remote) start_thread(wake_later, NULL);
    return ready;
}

static bool is_silent(Question *q) {
    AcquireSRWLockShared(&q->lock);
    bool is = q->about && !q->ready && GetTickCount64() - q->since > SILENT_MS;
    ReleaseSRWLockShared(&q->lock);
    return is;
}

// --- Dates as the user's language writes them

static wchar_t *locale_text(const wchar_t *locale, LCTYPE what) {
    int n = GetLocaleInfoEx(locale, what, NULL, 0);
    wchar_t *out = need(calloc((size_t)(n > 0 ? n : 0) + 1, sizeof *out));
    if (n > 0) GetLocaleInfoEx(locale, what, out, n);
    return out;
}

// Years and months are counted as Blood does, also where Windows has another calendar.
static wchar_t *calendar_text(const wchar_t *locale, CALTYPE what, LCTYPE otherwise) {
    wchar_t text[120];
    return GetCalendarInfoEx(locale, CAL_GREGORIAN, NULL, what, text, 120, NULL) > 1 ? wide_copy(text) : locale_text(locale, otherwise);
}

// The long date in few letters and without the weekday: "MMM d, yyyy". Windows has no such date of its own.
static wchar_t *medium_date(const wchar_t *locale) {
    wchar_t *from = locale_text(locale, LOCALE_SLONGDATE), *out = need(calloc(wcslen(from) + 1, sizeof *out));
    size_t n = 0;
    bool skip = false;
    for (const wchar_t *c = from; *c;) {
        size_t run = 1;
        while (c[run] == *c) run++;
        if (*c == L'd' && run > 2) {
            // With what stands between it and the next part, or the one before when it is the last.
            c += run;
            if (!wcspbrk(c, L"dMy")) { while (n && !wcschr(L"dMy'.", out[n - 1])) n--; break; }
            skip = true;
            continue;
        }
        if (*c == L'\'') {
            const wchar_t *end = wcschr(c + 1, L'\'');
            size_t len = end ? (size_t)(end - c) + 1 : wcslen(c);
            if (!skip) memcpy(out + n, c, len * sizeof(wchar_t)), n += len;
            c += len;
            continue;
        }
        if (wcschr(L"dMy", *c)) skip = false;
        if (*c == L'M' && run > 3) memcpy(out + n, L"MMM", 3 * sizeof(wchar_t)), n += 3;
        else if (!skip && *c != L'g') memcpy(out + n, c, run * sizeof(wchar_t)), n += run;
        c += run;
    }
    while (n && wcschr(L" ,/-", out[n - 1])) n--;
    out[n] = 0;
    if (!n) free(out), out = locale_text(locale, LOCALE_SSHORTDATE);
    free(from);
    return out;
}

// The same in the letters that Unicode has for it: "MMM d, y".
static void add_pattern(Text *all, const wchar_t *pattern) {
    for (const wchar_t *c = pattern; *c;) {
        size_t run = 1;
        if (*c == L'\'') {
            const wchar_t *end = wcschr(c + 1, L'\'');
            run = end ? (size_t)(end - c) + 1 : wcslen(c);
        } else if (wcschr(L"dMyghHmst", *c)) while (c[run] == *c) run++;
        if (*c == L'd' && run > 2) add(all, run > 3 ? "EEEE" : "EEE");
        else if (*c == L'y' && run > 2) add(all, "y");
        else if (*c == L't') add(all, "a");
        else if (*c != L'g') {
            wchar_t *part = wide_copy(c);
            part[run] = 0;
            char *text = bc_utf8(part, NULL);
            add(all, text);
            free(text), free(part);
        }
        c += run;
    }
}

static wchar_t *date_in(SYSTEMTIME day, const wchar_t *pattern) {
    wchar_t out[200] = L"";
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, pattern ? 0 : DATE_LONGDATE, &day, pattern, out, 200, NULL);
    return wide_copy(out);
}

static const char *near_day(SYSTEMTIME then) {
    SYSTEMTIME day = local_time(unix_now());
    if (then.wYear == day.wYear && then.wMonth == day.wMonth && then.wDay == day.wDay) return "Today";
    FILETIME t;
    day.wHour = 12;
    SystemTimeToFileTime(&day, &t);
    t = file_time(((uint64_t)t.dwHighDateTime << 32 | t.dwLowDateTime) - 864000000000ull);
    FileTimeToSystemTime(&t, &day);
    return then.wYear == day.wYear && then.wMonth == day.wMonth && then.wDay == day.wDay ? "Yesterday" : NULL;
}

// The time of day and the day, as text to free. With `few` the day is in few letters.
static void time_words(int64_t when, bool few, char **time, char **day) {
    SYSTEMTIME then = local_time(when);
    wchar_t clock[80] = L"";
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &then, NULL, clock, 80);
    const char *soon = near_day(then);
    wchar_t *pattern = few && !soon ? medium_date(LOCALE_NAME_USER_DEFAULT) : NULL, *date = soon ? NULL : date_in(then, pattern);
    *time = bc_utf8(clock, NULL);
    *day = soon ? copy_of(soon) : bc_utf8(date, NULL);
    free(pattern), free(date);
}

static char *time_and_day(int64_t when) {
    char *time, *day;
    time_words(when, true, &time, &day);
    Text both = {};
    addf(&both, "%s, %s", day, time);
    free(time), free(day);
    return both.data;
}

int64_t bloodcast_utc_offset(void) {
    DYNAMIC_TIME_ZONE_INFORMATION zone = {};
    DWORD now = GetDynamicTimeZoneInformation(&zone);
    return -60ll * (zone.Bias + (now == TIME_ZONE_ID_DAYLIGHT ? zone.DaylightBias : now == TIME_ZONE_ID_STANDARD ? zone.StandardBias : 0));
}

static void add_word(Text *all, wchar_t *word, const char *end) {
    char *text = bc_utf8(word, NULL), *from = text + strspn(text, " ");
    size_t n = strlen(from);
    while (n && from[n - 1] == ' ') n--;
    add_bytes(all, from, n);
    add(all, end);
    free(text), free(word);
}

// Writes how dates are written in `locale`, such as fr-FR, or by the user when it is empty: the lines that `date_words`
// reads. Returns their length, or 0 for a locale that Windows does not know.
uint64_t bloodcast_date_words(const uint8_t *locale, size_t len, uint8_t *out, size_t cap) {
    wchar_t *name = bc_wide(locale, len);
    for (wchar_t *c = name; c && *c; c++) if (*c == L'_') *c = L'-';
    const wchar_t *l = len ? name : LOCALE_NAME_USER_DEFAULT;
    bool known = name && (!len || IsValidLocaleName(name));
    if (known && len) {
        // Any tag that is well formed counts as valid since Windows 10.
        wchar_t *is = locale_text(name, LOCALE_SENGLISHLANGUAGENAME);
        known = *is && wcsncmp(is, L"Unknown", 7);
        free(is);
    }
    if (!known) return free(name), 0;
    Text all = {};
    for (DWORD i = 0; i < 12; i++) add_word(&all, calendar_text(l, (CAL_SMONTHNAME1 + i) | CAL_RETURN_GENITIVE_NAMES, LOCALE_SMONTHNAME1 + i), i < 11 ? "\t" : "\n");
    for (DWORD i = 0; i < 12; i++) add_word(&all, calendar_text(l, (CAL_SABBREVMONTHNAME1 + i) | CAL_RETURN_GENITIVE_NAMES, LOCALE_SABBREVMONTHNAME1 + i), i < 11 ? "\t" : "\n");
    // Windows begins with Monday.
    for (DWORD i = 0; i < 7; i++) add_word(&all, calendar_text(l, CAL_SDAYNAME1 + (i + 6) % 7, LOCALE_SDAYNAME1 + (i + 6) % 7), i < 6 ? "\t" : "\n");
    for (DWORD i = 0; i < 7; i++) add_word(&all, calendar_text(l, CAL_SABBREVDAYNAME1 + (i + 6) % 7, LOCALE_SABBREVDAYNAME1 + (i + 6) % 7), i < 6 ? "\t" : "\n");
    add_word(&all, locale_text(l, LOCALE_SAM), "\t");
    add_word(&all, locale_text(l, LOCALE_SPM), "\n");
    wchar_t *date = medium_date(l), *clock = locale_text(l, LOCALE_SSHORTTIME);
    add_pattern(&all, date), add(&all, "\n");
    add_pattern(&all, clock), add(&all, "\n");
    add_pattern(&all, date), add(&all, ", "), add_pattern(&all, clock), add(&all, "\n");
    add_word(&all, locale_text(l, LOCALE_SDECIMAL), "");
    uint64_t wrote = put_text(all.data, out, cap);
    free(date), free(clock), free(name), free(all.data);
    return wrote;
}

// --- Kinds of files. One letter each: d folder, i image, v video, a audio, t document, z archive, o anything else.

static char letter_of_ending(const char *name) {
    static const struct { char letter; const char *endings; } kinds[] = {
        { 't', " txt md markdown rst log csv tsv pdf doc docx docm dot dotx odt ods odp odg rtf xls xlsx xlsm xlsb ppt pptx pptm pps ppsx epub mobi azw3 djvu xps oxps tex bib json jsonc xml xsd xsl yaml yml toml ini cfg conf env html htm xhtml mhtml css scss less js mjs cjs jsx ts tsx mts vue svelte py pyw rb php java kt kts c h cpp cc cxx hpp hh cs vb fs go rs swift m mm blood zig lua pl r jl sql sh bash zsh fish ps1 psm1 bat cmd reg gradle cmake make mk diff patch one onepkg msg eml ics vcf pages numbers key tinycast srt vtt " },
        { 'i', " png jpg jpeg jpe jfif gif bmp dib webp tif tiff heic heif avif svg ico icns psd ai eps raw cr2 cr3 nef arw dng orf rw2 raf jxl jxr wdp tga dds xcf kra " },
        { 'v', " mp4 m4v mov avi mkv webm wmv mpg mpeg mpe 3gp 3g2 flv f4v ogv m2ts vob asf divx " },
        { 'a', " mp3 m4a m4b wav flac ogg oga opus aac wma aif aiff alac mid midi amr ape mka " },
        { 'z', " zip 7z rar tar gz tgz bz2 tbz2 xz txz zst lz lz4 lzma cab iso img vhd vhdx jar war apk deb rpm msi msix msixbundle appx appxbundle dmg wim cpio z cbz cbr " },
    };
    const char *dot = strrchr(name, '.');
    size_t n = dot ? strlen(dot + 1) : 0;
    if (!n || n > 12) return 'o';
    char key[16];
    snprintf(key, sizeof key, " %s ", dot + 1);
    for (char *c = key; *c; c++) *c = (char)tolower((uint8_t)*c);
    for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++) if (strstr(kinds[i].endings, key)) return kinds[i].letter;
    // The others as Windows or an app that was installed says. Asking takes a while, so the answers are kept.
    static struct { char key[16], letter; } known[512];
    static SRWLOCK lock = SRWLOCK_INIT;
    uint32_t at = 2166136261u;
    for (char *c = key; *c; c++) at = (at ^ (uint8_t)*c) * 16777619u;
    at %= 512;
    AcquireSRWLockExclusive(&lock);
    if (strcmp(known[at].key, key)) {
        wchar_t *ending = bc_wide(dot, strlen(dot));
        PERCEIVED type = PERCEIVED_TYPE_UNSPECIFIED;
        PERCEIVEDFLAG flag;
        if (ending) AssocGetPerceivedType(ending, &type, &flag, NULL);
        free(ending);
        known[at].letter = type == PERCEIVED_TYPE_TEXT || type == PERCEIVED_TYPE_DOCUMENT ? 't' : type == PERCEIVED_TYPE_IMAGE ? 'i' : type == PERCEIVED_TYPE_VIDEO ? 'v' : type == PERCEIVED_TYPE_AUDIO ? 'a' : type == PERCEIVED_TYPE_COMPRESSED ? 'z' : 'o';
        strcpy_s(known[at].key, sizeof known[at].key, key);
    }
    char letter = known[at].letter;
    ReleaseSRWLockExclusive(&lock);
    return letter;
}

// --- When files were opened, from the shortcuts that Windows keeps of them

typedef struct { char *path; int64_t when; } Opened;
static SRWLOCK opened_lock = SRWLOCK_INIT;
static Opened *opened;
static size_t opened_count, opened_cap;
static FILETIME opened_as_of;

// Where the shortcut at `path` leads, and with `args` what it starts that with, both to free, or NULL.
static wchar_t *target_of(const wchar_t *path, wchar_t **args) {
    IShellLinkW *link = NULL;
    IPersistFile *file = NULL;
    wchar_t *out = NULL, is[1024] = L"";
    if (args) *args = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link)) && SUCCEEDED(IShellLinkW_QueryInterface(link, &IID_IPersistFile, (void **)&file)) && SUCCEEDED(IPersistFile_Load(file, path, STGM_READ | STGM_SHARE_DENY_NONE))) {
        if (IShellLinkW_GetPath(link, is, 1024, NULL, 0) == S_OK && *is) out = wide_copy(is);
        if (args && SUCCEEDED(IShellLinkW_GetArguments(link, is, 1024))) *args = wide_copy(is);
    }
    if (file) IPersistFile_Release(file);
    if (link) IShellLinkW_Release(link);
    return out;
}

// Reads them again when there are new ones.
static void note_opened(void) {
    wchar_t *folder = NULL, at[1200];
    WIN32_FILE_ATTRIBUTE_DATA is = {};
    AcquireSRWLockExclusive(&opened_lock);
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Recent, KF_FLAG_DONT_VERIFY, NULL, &folder)) && GetFileAttributesExW(folder, GetFileExInfoStandard, &is) && CompareFileTime(&is.ftLastWriteTime, &opened_as_of)) {
        opened_as_of = is.ftLastWriteTime;
        for (size_t i = 0; i < opened_count; i++) free(opened[i].path);
        opened_count = 0;
        WIN32_FIND_DATAW e;
        _snwprintf_s(at, 1200, _TRUNCATE, L"%ls\\*.lnk", folder);
        HANDLE all = FindFirstFileExW(at, FindExInfoBasic, &e, FindExSearchNameMatch, NULL, 0);
        if (all != INVALID_HANDLE_VALUE) {
            do {
                _snwprintf_s(at, 1200, _TRUNCATE, L"%ls\\%ls", folder, e.cFileName);
                wchar_t *target = target_of(at, NULL);
                if (!target) continue;
                if (opened_count == opened_cap) opened = need(realloc(opened, (opened_cap = opened_cap ? opened_cap * 2 : 256) * sizeof *opened));
                opened[opened_count++] = (Opened){ bc_utf8_path(target, NULL), unix_time(e.ftLastWriteTime) };
                free(target);
            } while (FindNextFileW(all, &e));
            FindClose(all);
        }
    }
    CoTaskMemFree(folder);
    ReleaseSRWLockExclusive(&opened_lock);
}

static int64_t last_opened(const char *path) {
    int64_t when = 0;
    AcquireSRWLockShared(&opened_lock);
    for (size_t i = 0; i < opened_count; i++) if (opened[i].when > when && !_stricmp(opened[i].path, path)) when = opened[i].when;
    ReleaseSRWLockShared(&opened_lock);
    return when;
}

// --- Comparing names, for which names.inc asks for a few things that only other systems have

static wint_t lower_letter(wint_t c) {
    wchar_t from = (wchar_t)c, to;
    return LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, &from, 1, &to, 1, NULL, NULL, 0) == 1 ? to : c;
}

static char *next_part(char **rest, const char *between) {
    char *part = *rest;
    if (!part) return NULL;
    char *end = part + strcspn(part, between);
    *rest = *end ? end + 1 : NULL;
    *end = 0;
    return part;
}

typedef int locale_t;
typedef volatile LONG pthread_once_t;
#define PTHREAD_ONCE_INIT 0
#define LC_CTYPE_MASK 0
// Only the thread that looks for files compares names.
#define pthread_once(once, run) (*(once) ? 0 : ((run)(), *(once) = 1))
#define newlocale(mask, name, base) 1
#define towlower_l(c, locale) lower_letter(c)
#define strsep next_part
#include "../names.inc"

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

// --- The Recycle Bin

// Windows deletes for good what the Recycle Bin does not take, as on a disk elsewhere. This stops it before.
typedef struct { IFileOperationProgressSink it; bool refused, kept; } Guard;
typedef IFileOperationProgressSink Sink;

static HRESULT STDMETHODCALLTYPE guard_is(Sink *s, REFIID id, void **out) {
    bool is = IsEqualIID(id, &IID_IUnknown) || IsEqualIID(id, &IID_IFileOperationProgressSink);
    *out = is ? s : NULL;
    return is ? S_OK : E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE guard_count(Sink *s) { return 1; }
static HRESULT STDMETHODCALLTYPE guard_start(Sink *s) { return S_OK; }
static HRESULT STDMETHODCALLTYPE guard_over(Sink *s, HRESULT how) { return S_OK; }
static HRESULT STDMETHODCALLTYPE guard_rename(Sink *s, DWORD f, IShellItem *i, LPCWSTR n) { return S_OK; }
static HRESULT STDMETHODCALLTYPE guard_renamed(Sink *s, DWORD f, IShellItem *i, LPCWSTR n, HRESULT h, IShellItem *c) { return S_OK; }
static HRESULT STDMETHODCALLTYPE guard_move(Sink *s, DWORD f, IShellItem *i, IShellItem *to, LPCWSTR n) { return S_OK; }
static HRESULT STDMETHODCALLTYPE guard_moved(Sink *s, DWORD f, IShellItem *i, IShellItem *to, LPCWSTR n, HRESULT h, IShellItem *c) { return S_OK; }
static HRESULT STDMETHODCALLTYPE guard_delete(Sink *s, DWORD flags, IShellItem *i) {
    if (flags & TSF_DELETE_RECYCLE_IF_POSSIBLE) return S_OK;
    ((Guard *)s)->refused = true;
    return E_ABORT;
}
static HRESULT STDMETHODCALLTYPE guard_deleted(Sink *s, DWORD f, IShellItem *i, HRESULT how, IShellItem *created) {
    if (SUCCEEDED(how) && created) ((Guard *)s)->kept = true;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE guard_new(Sink *s, DWORD f, IShellItem *to, LPCWSTR n) { return S_OK; }
static HRESULT STDMETHODCALLTYPE guard_made(Sink *s, DWORD f, IShellItem *to, LPCWSTR n, LPCWSTR t, DWORD a, HRESULT h, IShellItem *c) { return S_OK; }
static HRESULT STDMETHODCALLTYPE guard_progress(Sink *s, UINT all, UINT done) { return S_OK; }

static IFileOperationProgressSinkVtbl guard_calls = { guard_is, guard_count, guard_count, guard_start, guard_over, guard_rename, guard_renamed, guard_move, guard_moved, guard_move, guard_moved, guard_delete, guard_deleted, guard_new, guard_made, guard_progress, guard_start, guard_start, guard_start };

static DWORD WINAPI put_in_bin(void *path) {
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileOperation *work = NULL;
    IShellItem *item = shell_item(path);
    Guard guard = { { &guard_calls }, false, false };
    BOOL stopped = TRUE;
    HRESULT how = E_FAIL;
    if (item && SUCCEEDED(CoCreateInstance(&CLSID_FileOperation, NULL, CLSCTX_ALL, &IID_IFileOperation, (void **)&work))) {
        IFileOperation_SetOperationFlags(work, FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI | FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE);
        if (SUCCEEDED(IFileOperation_DeleteItem(work, item, &guard.it)) && SUCCEEDED(how = IFileOperation_PerformOperations(work))) IFileOperation_GetAnyOperationsAborted(work, &stopped);
    }
    if (work) IFileOperation_Release(work);
    if (item) IShellItem_Release(item);
    CoUninitialize();
    return SUCCEEDED(how) && !stopped && !guard.refused && guard.kept;
}

// Moves the file at `path` to the Recycle Bin, from where it can be put back. Returns 0 when that did not work, and then it is still there.
uint64_t bloodcast_trash(const uint8_t *bytes, size_t len) {
    char *path = text_of(bytes, len);
    while (len > 3 && path[len - 1] == '/') path[--len] = 0;
    DWORD done = 0;
    if (is_rooted(path) && len > 3 && is_there(path)) {
        HANDLE t = CreateThread(NULL, 0, put_in_bin, path, 0, NULL);
        if (t) WaitForSingleObject(t, INFINITE), GetExitCodeThread(t, &done), CloseHandle(t);
    }
    free(path);
    return done;
}

// --- Opening

typedef struct { char *what, *app; bool as_text; uint64_t run; volatile LONG users, over; DWORD wrong; HANDLE done; } Opening;

static void drop_opening(Opening *o) {
    if (InterlockedDecrement(&o->users)) return;
    free(o->what), free(o->app);
    CloseHandle(o->done);
    free(o);
}

static DWORD start_up(const wchar_t *file, const wchar_t *args, const wchar_t *class) {
    static const wchar_t *const programs[] = { L".exe", L".com", L".bat", L".cmd", NULL };
    wchar_t *folder = NULL;
    // A program may look for its own files where it is started.
    if (is_one_of(PathFindExtensionW(file), programs)) folder = wide_copy(file), PathRemoveFileSpecW(folder);
    SHELLEXECUTEINFOW how = { .cbSize = sizeof how, .fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC | (class ? SEE_MASK_CLASSNAME : 0), .lpFile = file, .lpParameters = args, .lpDirectory = folder, .lpClass = class, .nShow = SW_SHOWNORMAL };
    DWORD wrong = ShellExecuteExW(&how) ? 0 : GetLastError();
    free(folder);
    // The user said no to what Windows asked first.
    return wrong == ERROR_CANCELLED ? 0 : wrong;
}

static DWORD open_plain(const Opening *o) {
    bool file = is_rooted(o->what);
    wchar_t *what = file || !_strnicmp(o->what, "shell:", 6) ? bc_wide_path(o->what, strlen(o->what)) : bc_wide(o->what, strlen(o->what));
    if (!what) return ERROR_FILE_NOT_FOUND;
    DWORD wrong = start_up(what, NULL, o->as_text && file && !is_folder(what) ? L".txt" : NULL);
    if (wrong == ERROR_NO_ASSOCIATION && file) {
        // Windows asks which app it shall be.
        OPENASINFO with = { what, NULL, OAIF_ALLOW_REGISTRATION | OAIF_EXEC };
        HRESULT how = SHOpenWithDialog(NULL, &with);
        if (SUCCEEDED(how) || how == HRESULT_FROM_WIN32(ERROR_CANCELLED)) wrong = 0;
    }
    free(what);
    return wrong;
}

static DWORD error_of(HRESULT how) { return SUCCEEDED(how) ? 0 : HRESULT_FACILITY(how) == FACILITY_WIN32 ? (DWORD)HRESULT_CODE(how) : ERROR_GEN_FAILURE; }

static DWORD open_in_app(const Opening *o) {
    HRESULT how = E_FAIL;
    bool tried = false, file = is_rooted(o->what);
    IDataObject *data = NULL;
    IShellItem *item = shell_item(o->what);
    if (item) IShellItem_BindToHandler(item, NULL, &BHID_DataObject, &IID_IDataObject, (void **)&data);
    // One of those that `bloodcast_openers` told of.
    for (int pass = 0; pass < (file ? 2 : 1) && !tried && data; pass++) {
        IEnumAssocHandlers *all = openers_of(o->what, pass ? ASSOC_FILTER_NONE : ASSOC_FILTER_RECOMMENDED);
        for (IAssocHandler *one = NULL; all && !tried && IEnumAssocHandlers_Next(all, 1, &one, NULL) == S_OK; IAssocHandler_Release(one)) {
            wchar_t *name = NULL;
            if (SUCCEEDED(IAssocHandler_GetName(one, &name))) {
                char *at = bc_utf8_path(name, NULL);
                // A browser is rather given an address behind its name.
                if (!_stricmp(at, o->app) && (file || !is_rooted(at))) tried = true, how = IAssocHandler_Invoke(one, data);
                free(at);
            }
            CoTaskMemFree(name);
        }
        if (all) IEnumAssocHandlers_Release(all);
    }
    if (!tried && item && is_store_app(o->app)) {
        IApplicationActivationManager *starter = NULL;
        IShellItemArray *items = NULL;
        DWORD process;
        wchar_t *id = bc_wide(o->app + 17, strlen(o->app + 17));
        if (id && SUCCEEDED(SHCreateShellItemArrayFromShellItem(item, &IID_IShellItemArray, (void **)&items)) && SUCCEEDED(CoCreateInstance(&CLSID_ApplicationActivationManager, NULL, CLSCTX_LOCAL_SERVER, &IID_IApplicationActivationManager, (void **)&starter))) {
            tried = true;
            how = file ? IApplicationActivationManager_ActivateForFile(starter, id, items, L"open", &process) : IApplicationActivationManager_ActivateForProtocol(starter, id, items, &process);
        }
        if (starter) IApplicationActivationManager_Release(starter);
        if (items) IShellItemArray_Release(items);
        free(id);
    }
    if (data) IDataObject_Release(data);
    if (item) IShellItem_Release(item);
    if (tried) return error_of(how);
    if (!is_rooted(o->app)) return ERROR_FILE_NOT_FOUND;
    // A program takes what stands behind its name. No path has a quote in it, and an address needs none.
    Text args = {};
    add(&args, "\"");
    for (const char *c = o->what; *c; c++) if (*c == '"') add(&args, "%22"); else add_bytes(&args, *c == '/' && file ? "\\" : c, 1);
    add(&args, "\"");
    wchar_t *app = bc_wide_path(o->app, strlen(o->app)), *with = bc_wide(args.data, args.len);
    DWORD wrong = app && with ? start_up(app, with, NULL) : ERROR_FILE_NOT_FOUND;
    free(app), free(with), free(args.data);
    return wrong;
}

static DWORD WINAPI open_it(void *arg) {
    Opening *o = arg;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    o->wrong = o->app ? open_in_app(o) : open_plain(o);
    CoUninitialize();
    bool left = InterlockedExchange(&o->over, 1);
    SetEvent(o->done);
    if (left && o->wrong) bc_note_failure(o->run, o->wrong & 255 ? (int)(o->wrong & 255) : 1), wake();
    drop_opening(o);
    return 0;
}

// Starts it on a thread of its own, as some apps take seconds to answer, and waits long enough to hear of what goes wrong at once.
static uint64_t begin_opening(char *what, char *app, bool as_text) {
    Opening *o = need(calloc(1, sizeof *o));
    *o = (Opening){ what, app, as_text, bc_next_run(), 2, 0, 0, CreateEventW(NULL, TRUE, FALSE, NULL) };
    // The palette has the keyboard, and the app that opens is to get it.
    AllowSetForegroundWindow(ASFW_ANY);
    uint64_t run = 0;
    if (start_thread(open_it, o)) {
        WaitForSingleObject(o->done, 700);
        run = InterlockedExchange(&o->over, 1) && o->wrong ? 0 : o->run;
    } else o->users = 1;
    drop_opening(o);
    return run;
}

// Whether an app has said that it takes such addresses.
static bool takes_links(const char *url) {
    size_t n = strcspn(url, ":");
    if (!url[n] || n < 2) return false;
    wchar_t *scheme = bc_wide(url, n);
    bool takes = scheme && !wcspbrk(scheme, L"\\/") && !RegGetValueW(HKEY_CLASSES_ROOT, scheme, L"URL Protocol", RRF_RT_ANY, NULL, NULL, NULL);
    free(scheme);
    return takes;
}

static ULONGLONG settings_opened;

// Opens a file, folder or app when `what` is an absolute path or `shell:AppsFolder/ID`, else a link, and `as_text` in the user's
// text editor. Returns a run number at once, or 0 when the file is gone or no app takes such links.
uint64_t bloodcast_open(uint64_t as_text, const uint8_t *bytes, size_t len) {
    char *what = text_of(bytes, len);
    bool may = is_rooted(what) ? is_far(what) || is_there(what) : !_strnicmp(what, "shell:", 6) || takes_links(what);
    if (!may) return free(what), 0;
    if (!_strnicmp(what, "ms-settings:", 12)) settings_opened = GetTickCount64();
    return begin_opening(what, NULL, as_text != 0);
}

// Opens the file at `path`, or a link, in the app at `app`. Returns a run number at once, or 0 when either is gone.
uint64_t bloodcast_open_with(const uint8_t *path, size_t len, const uint8_t *app, size_t app_len) {
    char *what = text_of(path, len), *with = text_of(app, app_len);
    bool may = *what && *with && (!is_rooted(what) || is_far(what) || is_there(what)) && (!is_rooted(with) || is_far(with) || is_there(with));
    if (!may) return free(what), free(with), 0;
    return begin_opening(what, with, false);
}

static DWORD WINAPI show_it(void *path) {
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    wchar_t *wide = bc_wide_path(path, strlen(path));
    PIDLIST_ABSOLUTE item = NULL;
    if (wide && SUCCEEDED(SHParseDisplayName(wide, NULL, &item, 0, NULL))) SHOpenFolderAndSelectItems(item, 0, NULL, 0);
    CoTaskMemFree((void *)item);
    free(wide), free(path);
    CoUninitialize();
    return 0;
}

// Shows a file in Explorer. Returns 0 when it is gone.
uint64_t bloodcast_reveal(const uint8_t *bytes, size_t len) {
    use_com();
    char *path = text_of(bytes, len);
    IShellItem *app = is_store_app(path) ? shell_item(path) : NULL;
    bool there = app || (is_rooted(path) && is_there(path));
    if (app) IShellItem_Release(app);
    AllowSetForegroundWindow(ASFW_ANY);
    if (there && start_thread(show_it, path)) return 1;
    free(path);
    return 0;
}

typedef struct { HWND settings, ours; } Beside;

static BOOL CALLBACK find_beside(HWND window, LPARAM out) {
    Beside *b = (Beside *)out;
    wchar_t text[MAX_PATH] = L"";
    DWORD process = 0;
    if (!IsWindowVisible(window) || IsIconic(window)) return TRUE;
    GetClassNameW(window, text, MAX_PATH);
    if (!b->settings && !wcscmp(text, L"ApplicationFrameWindow")) {
        HWND inside = FindWindowExW(window, NULL, L"Windows.UI.Core.CoreWindow", NULL);
        if (inside) GetWindowThreadProcessId(inside, &process);
        HANDLE p = process ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process) : NULL;
        DWORD n = MAX_PATH;
        if (p && QueryFullProcessImageNameW(p, 0, text, &n) && !_wcsicmp(PathFindFileNameW(text), L"SystemSettings.exe")) b->settings = window;
        if (p) CloseHandle(p);
        return TRUE;
    }
    GetWindowThreadProcessId(window, &process);
    if (process == GetCurrentProcessId() && window != bc_palette() && !b->ours && !GetWindow(window, GW_OWNER) && GetWindowTextLengthW(window)) b->ours = window;
    return TRUE;
}

// Once Windows Settings shows the page that Bloodcast opened, moves Bloodcast's settings beside it, on the side with more room, so
// that what to do there stays in sight. Leaves them alone when nothing is covered.
void bloodcast_step_aside(void) {
    if (!settings_opened) return;
    if (GetTickCount64() - settings_opened > 15000) { settings_opened = 0; return; }
    Beside b = {};
    EnumWindows(find_beside, (LPARAM)&b);
    if (!b.settings || !b.ours) return;
    settings_opened = 0;
    RECT r, f, both;
    MONITORINFO on = { sizeof on };
    if (!GetWindowRect(b.settings, &r) || !GetWindowRect(b.ours, &f) || !IntersectRect(&both, &r, &f) || !GetMonitorInfoW(MonitorFromWindow(b.ours, MONITOR_DEFAULTTONEAREST), &on)) return;
    RECT room = on.rcWork;
    LONG w = f.right - f.left, gap = MulDiv(12, (int)GetDpiForWindow(b.ours), 96), left = r.left - w - gap, right = r.right + gap;
    LONG x = r.left - room.left >= room.right - r.right ? max(room.left, left) : min(room.right - w, right);
    SetWindowPos(b.ours, NULL, x, f.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// Windows tells no app which single settings stand on the pages of its Settings.
uint64_t bloodcast_places(const uint8_t *pages, size_t len, uint8_t *out, size_t cap) { return 0; }

// --- What WordNet says about a word, where it is installed, see meaning.blood. Its files are sorted lines of text: an index of
// the words for each part of speech, which tells where in another file each meaning stands, and a list of irregular forms.

#define MOST_EACH 6

typedef struct { const char *data; size_t len; } Lines;

static Lines open_lines(const char *place, const char *kind, const char *part) {
    Text path = {};
    // `index.noun`, but `noun.exc`
    if (*kind) addf(&path, "%s/%s.%s", place, kind, part); else addf(&path, "%s/%s.exc", place, part);
    wchar_t *wide = long_path(path.data);
    Lines l = {};
    HANDLE file = wide ? CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL) : INVALID_HANDLE_VALUE;
    LARGE_INTEGER size = {};
    if (file != INVALID_HANDLE_VALUE) {
        HANDLE map = GetFileSizeEx(file, &size) && size.QuadPart ? CreateFileMappingW(file, NULL, PAGE_READONLY, 0, 0, NULL) : NULL;
        if (map) {
            l.data = MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
            l.len = l.data ? (size_t)size.QuadPart : 0;
            CloseHandle(map);
        }
        CloseHandle(file);
    }
    free(wide), free(path.data);
    return l;
}

static void close_lines(Lines l) { if (l.data) UnmapViewOfFile(l.data); }

// The line that begins with `word` and a space, to free, or NULL.
static char *line_of(Lines l, const char *word) {
    size_t lo = 0, hi = l.len, n = strlen(word);
    while (lo < hi) {
        size_t s = lo + (hi - lo) / 2;
        while (s > lo && l.data[s - 1] != '\n') s--;
        const char *nl = memchr(l.data + s, '\n', l.len - s);
        size_t e = nl ? (size_t)(nl - l.data) : l.len, len = 0;
        while (s + len < e && l.data[s + len] != ' ') len++;
        int order = memcmp(word, l.data + s, n < len ? n : len);
        if (!order) order = n < len ? -1 : n > len;
        if (!order) return text_of(l.data + s, e - s);
        if (order < 0) hi = s; else lo = e + 1;
    }
    return NULL;
}

// The next number in `*at`, or -1.
static long long next_number(const char **at) {
    char *end;
    long long n = strtoll(*at, &end, 10);
    if (end == *at) return -1;
    *at = end;
    return n;
}

static void skip_word(const char **at) { *at += strspn(*at, " "), *at += strcspn(*at, " "); }

// Adds what the words in the line `line` of an index mean. Returns how many of its meanings are known to be common.
static int add_meanings(Text *out, const char *place, const char *part, const char *line) {
    const char *at = line;
    skip_word(&at), skip_word(&at);
    long long all = next_number(&at), links = next_number(&at);
    if (all < 1 || links < 0) return 0;
    while (links--) skip_word(&at);
    next_number(&at);
    long long common = next_number(&at);
    if (common < 0) return 0;
    Lines l = open_lines(place, "data", part);
    for (int i = 0; i < all && i < MOST_EACH; i++) {
        long long where = next_number(&at);
        if (where < 0 || (size_t)where >= l.len) break;
        const char *nl = memchr(l.data + where, '\n', l.len - (size_t)where);
        if (!nl) break;
        char *one = text_of(l.data + where, (size_t)(nl - l.data) - (size_t)where), *text = strstr(one, " | ");
        if (text) {
            text += 3;
            // Examples follow it, in quotes.
            char *quote = strstr(text, "; \"");
            if (quote) *quote = 0;
            size_t n = strlen(text);
            while (n && (isspace((uint8_t)text[n - 1]) || text[n - 1] == ';')) text[--n] = 0;
            one_line(text);
            char *name = text_of(line, strcspn(line, " "));
            for (char *c = name; *c; c++) if (*c == '_') *c = ' ';
            addf(out, "%s\t%s\t%s\n", strcmp(part, "adj") ? strcmp(part, "adv") ? part : "adverb" : "adjective", name, text);
            free(name);
        }
        free(one);
    }
    close_lines(l);
    return (int)common;
}

// The line of an index for `word` or for what it is a form of: `goose` for `geese`, `run` for `running`.
static char *line_for(const char *place, const char *part, const char *word) {
    static const struct { const char *part, *end, *instead; } forms[] = {
        { "noun", "ches", "ch" }, { "noun", "shes", "sh" }, { "noun", "ses", "s" }, { "noun", "xes", "x" }, { "noun", "zes", "z" }, { "noun", "men", "man" }, { "noun", "ies", "y" }, { "noun", "s", "" },
        { "verb", "ies", "y" }, { "verb", "es", "e" }, { "verb", "es", "" }, { "verb", "s", "" }, { "verb", "ed", "e" }, { "verb", "ed", "" }, { "verb", "ing", "e" }, { "verb", "ing", "" },
        { "adj", "er", "e" }, { "adj", "er", "" }, { "adj", "est", "e" }, { "adj", "est", "" },
    };
    Lines index = open_lines(place, "index", part);
    char *line = line_of(index, word);
    if (!line) {
        Lines odd = open_lines(place, "", part);
        char *form = line_of(odd, word), *base = form ? strchr(form, ' ') : NULL;
        if (base) {
            base++;
            base[strcspn(base, " \r")] = 0;
            line = line_of(index, base);
        }
        free(form);
        close_lines(odd);
    }
    size_t n = strlen(word);
    for (size_t i = 0; !line && i < sizeof forms / sizeof *forms; i++) {
        size_t cut = strlen(forms[i].end);
        if (strcmp(forms[i].part, part) || n < cut + 2 || strcmp(word + n - cut, forms[i].end)) continue;
        Text base = {};
        addf(&base, "%.*s%s", (int)(n - cut), word, forms[i].instead);
        line = line_of(index, base.data);
        free(base.data);
    }
    close_lines(index);
    return line;
}

// Where WordNet is, to free, or NULL.
static char *wordnet(void) {
    static const wchar_t *const places[] = { L"%WNSEARCHDIR%", L"%WNHOME%\\dict", L"%ProgramFiles(x86)%\\WordNet\\2.1\\dict", L"%ProgramFiles%\\WordNet\\2.1\\dict", L"%ProgramFiles%\\WordNet\\3.0\\dict", L"%ProgramFiles%\\WordNet\\3.1\\dict", L"%LOCALAPPDATA%\\Programs\\WordNet\\dict", L"%USERPROFILE%\\WordNet\\dict" };
    for (size_t i = 0; i < sizeof places / sizeof *places; i++) {
        wchar_t folder[MAX_PATH + 1];
        DWORD n = ExpandEnvironmentStringsW(places[i], folder, MAX_PATH);
        // A variable that is not set stays as it is.
        if (!n || n > MAX_PATH || folder[0] == L'%') continue;
        char *place = bc_utf8_path(folder, NULL);
        Text index = {};
        addf(&index, "%s/index.noun", place);
        bool there = is_there(index.data);
        free(index.data);
        if (there) return place;
        free(place);
    }
    return NULL;
}

// Writes a line for each meaning: the part of speech, the word it is about, and the meaning, apart by tabs. The part of
// speech that people use most comes first. Only a tab when WordNet is not installed: Windows has no dictionary that an app may ask.
uint64_t bloodcast_meaning(const uint8_t *word, size_t len, uint8_t *out, size_t cap) {
    static const char *const parts[] = { "noun", "verb", "adj", "adv" };
    char *place = wordnet();
    if (!place) return put_text("\t", out, cap);
    if (!len || len > 100 || memchr(word, 0, len)) return free(place), 0;
    char *text = text_of(word, len);
    for (char *c = text; *c; c++) *c = *c == ' ' ? '_' : (char)tolower((uint8_t)*c);
    Text meant[4] = {}, all = {};
    int common[4] = {};
    for (int i = 0; i < 4; i++) {
        char *line = line_for(place, parts[i], text);
        if (line) common[i] = add_meanings(&meant[i], place, parts[i], line);
        free(line);
    }
    for (int turn = 0; turn < 4; turn++) {
        int best = -1;
        for (int i = 0; i < 4; i++) if (meant[i].len && (best < 0 || common[i] > common[best])) best = i;
        if (best < 0) break;
        add(&all, meant[best].data);
        free(meant[best].data);
        meant[best] = (Text){};
    }
    uint64_t wrote = put_text(all.data, out, cap);
    free(all.data), free(text), free(place);
    return wrote;
}

// --- Dragging a result out of the search, into another app or a folder. What is dragged is copied or linked, never moved:
// nothing else is offered, so the Recycle Bin refuses it too.

// As in loads.blood.
enum { LOAD_FILES = 1, LOAD_APP, LOAD_TEXT, LOAD_LINK, LOAD_PICTURE };

static uint64_t drag_over;
// A copied picture that was dropped, which another app may still be reading.
static char *dropped;
static ULONGLONG dropped_at;

static bool ready_to_drag(void) {
    static int ready;
    if (!ready) ready = SUCCEEDED(OleInitialize(NULL)) ? 1 : 2;
    return ready == 1;
}

static void remove_dropped(void) {
    wchar_t *wide = dropped ? long_path(dropped) : NULL;
    if (wide) DeleteFileW(wide);
    free(wide), free(dropped);
    dropped = NULL;
}

// The button went down on something that can be dragged. What takes a moment the first time is done now.
void bloodcast_drag_near(const uint8_t *paths, size_t len, uint64_t picture, uint64_t pictured) { ready_to_drag(); }

static void offer(IDataObject *to, CLIPFORMAT format, LONG index, const void *bytes, size_t len) {
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, len ? len : 1);
    void *at = memory ? GlobalLock(memory) : NULL;
    if (!at) { if (memory) GlobalFree(memory); return; }
    memcpy(at, bytes, len);
    GlobalUnlock(memory);
    FORMATETC how = { format, NULL, DVASPECT_CONTENT, index, TYMED_HGLOBAL };
    STGMEDIUM medium = { .tymed = TYMED_HGLOBAL, .hGlobal = memory };
    if (FAILED(IDataObject_SetData(to, &how, &medium, TRUE))) GlobalFree(memory);
}

static CLIPFORMAT format_of(const wchar_t *name) { return (CLIPFORMAT)RegisterClipboardFormatW(name); }

static void offer_text(IDataObject *to, CLIPFORMAT format, const char *text) {
    wchar_t *wide = bc_wide(text, strlen(text));
    if (wide) offer(to, format, -1, wide, (wcslen(wide) + 1) * sizeof *wide);
    free(wide);
}

// A name that a file can have.
static void file_name_of(const char *name, const wchar_t *ending, wchar_t *out, size_t cap) {
    wchar_t *wide = bc_wide(name, strlen(name));
    _snwprintf_s(out, cap, 80, L"%ls", wide ? wide : L"");
    free(wide);
    for (wchar_t *c = out; *c; c++) if (*c < 32 || wcschr(L"<>:\"/\\|?*", *c)) *c = L'-';
    size_t n = wcslen(out);
    while (n && (out[n - 1] == L' ' || out[n - 1] == L'.' || IS_HIGH_SURROGATE(out[n - 1]))) out[--n] = 0;
    if (!n) wcscpy_s(out, cap, L"Bloodcast");
    wcscat_s(out, cap, ending);
}

static IDataObject *data_of_files(const char *paths, bool *missing) {
    PIDLIST_ABSOLUTE items[1000];
    UINT n = 0;
    char *all = copy_of(paths), *rest = all;
    for (char *one; n < 1000 && (one = next_part(&rest, "\n"));) {
        if (!*one) continue;
        wchar_t *wide = bc_wide_path(one, strlen(one));
        if (!is_there(one) || !wide || FAILED(SHParseDisplayName(wide, NULL, &items[n], 0, NULL))) *missing = true;
        else n++;
        free(wide);
    }
    free(all);
    IShellItemArray *array = NULL;
    IDataObject *data = NULL;
    if (n && !*missing && SUCCEEDED(SHCreateShellItemArrayFromIDLists(n, (PCIDLIST_ABSOLUTE *)items, &array))) IShellItemArray_BindToHandler(array, NULL, &BHID_DataObject, &IID_IDataObject, (void **)&data);
    if (array) IShellItemArray_Release(array);
    for (UINT i = 0; i < n; i++) CoTaskMemFree((void *)items[i]);
    return data;
}

// Many apps take nothing but a file, so a copied picture is one while it is dragged.
static char *write_picture(const uint8_t *png, size_t len, const char *name) {
    wchar_t folder[MAX_PATH + 40], path[MAX_PATH + 200], file[100];
    DWORD n = GetTempPathW(MAX_PATH, folder), wrote = 0;
    if (!n || n > MAX_PATH) return NULL;
    wcscat_s(folder, MAX_PATH + 40, L"Bloodcast drag");
    CreateDirectoryW(folder, NULL);
    file_name_of(name, L".png", file, 100);
    _snwprintf_s(path, MAX_PATH + 200, _TRUNCATE, L"%ls\\%ls", folder, file);
    HANDLE to = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (to == INVALID_HANDLE_VALUE) return NULL;
    bool whole = WriteFile(to, png, (DWORD)len, &wrote, NULL) && wrote == len;
    CloseHandle(to);
    if (!whole) return DeleteFileW(path), NULL;
    return bc_utf8_path(path, NULL);
}

// What goes to the other app.
static IDataObject *data_for(uint64_t kind, uint64_t picture, const char *what, const char *name, bool *missing) {
    if (kind == LOAD_FILES || kind == LOAD_APP) return data_of_files(what, missing);
    IDataObject *data = NULL;
    if (kind == LOAD_PICTURE) {
        size_t len = 0;
        const uint8_t *png = bloodcast_picture ? bloodcast_picture(picture, &len) : NULL;
        remove_dropped();
        if (png) dropped = write_picture(png, len, name);
        if (dropped) data = data_of_files(dropped, missing);
        if (data) offer(data, format_of(L"PNG"), -1, png, len);
        *missing |= !data;
        return data;
    }
    if (!*what || FAILED(SHCreateDataObject(NULL, 0, NULL, NULL, &IID_IDataObject, (void **)&data))) return NULL;
    offer_text(data, CF_UNICODETEXT, what);
    if (kind == LOAD_LINK) {
        offer_text(data, format_of(CFSTR_INETURLW), what);
        // On the desktop or in a folder it becomes a file that opens it.
        Text file = {};
        addf(&file, "[InternetShortcut]\r\nURL=%s\r\n", what);
        FILEGROUPDESCRIPTORW about = { .cItems = 1 };
        about.fgd[0].dwFlags = FD_FILESIZE | FD_LINKUI;
        about.fgd[0].nFileSizeLow = (DWORD)file.len;
        file_name_of(name, L".url", about.fgd[0].cFileName, MAX_PATH);
        offer(data, format_of(CFSTR_FILEDESCRIPTORW), -1, &about, sizeof about);
        offer(data, format_of(CFSTR_FILECONTENTS), 0, file.data, file.len);
        free(file.data);
    }
    return data;
}

// Words that were lifted off the list. Files get a picture from Windows itself.
static void draw_card(IDataObject *data, const char *name, HWND window) {
    wchar_t *text = bc_wide(name, strlen(name));
    if (!text || !*text) return free(text);
    int dpi = (int)GetDpiForWindow(window), pad = MulDiv(10, dpi, 96), wide = MulDiv(240, dpi, 96), tall = MulDiv(54, dpi, 96);
    HDC dc = CreateCompatibleDC(NULL);
    NONCLIENTMETRICSW look = { sizeof look };
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof look, &look, 0, (UINT)dpi);
    HFONT font = CreateFontIndirectW(&look.lfMessageFont);
    HGDIOBJ old_font = SelectObject(dc, font);
    RECT r = { 0, 0, wide, 0 };
    UINT how = DT_NOPREFIX | DT_WORDBREAK | DT_EDITCONTROL | DT_END_ELLIPSIS;
    DrawTextW(dc, text, -1, &r, how | DT_CALCRECT);
    SIZE size = { min(r.right, wide) + 2 * pad, min(r.bottom, tall) + 2 * pad };
    BITMAPINFO info = { { sizeof info.bmiHeader, size.cx, -size.cy, 1, 32, BI_RGB } };
    uint32_t *px = NULL;
    HBITMAP card = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    if (card) {
        HGDIOBJ old = SelectObject(dc, card);
        RECT whole = { 0, 0, size.cx, size.cy }, in = { pad, pad, size.cx - pad, size.cy - pad };
        FillRect(dc, &whole, GetSysColorBrush(COLOR_WINDOW));
        FrameRect(dc, &whole, GetSysColorBrush(COLOR_ACTIVEBORDER));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
        DrawTextW(dc, text, -1, &in, how);
        GdiFlush();
        for (LONG i = 0; i < size.cx * size.cy; i++) px[i] |= 0xFF000000u;
        SelectObject(dc, old);
        SHDRAGIMAGE image = { size, { MulDiv(16, dpi, 96), size.cy / 2 }, card, CLR_NONE };
        IDragSourceHelper *helper = NULL;
        // It takes the card over.
        if (SUCCEEDED(CoCreateInstance(&CLSID_DragDropHelper, NULL, CLSCTX_INPROC_SERVER, &IID_IDragSourceHelper, (void **)&helper)) && SUCCEEDED(IDragSourceHelper_InitializeFromBitmap(helper, &image, data))) card = NULL;
        if (helper) IDragSourceHelper_Release(helper);
    }
    if (card) DeleteObject(card);
    SelectObject(dc, old_font);
    DeleteObject(font), DeleteDC(dc), free(text);
}

// Drags what was pressed last. Returns 0 when the button is up already, 1 once the drag began, and 2 when what it is of is gone.
// Windows follows the pointer until it is let go before this returns, so `bloodcast_drag_end` knows the end at once.
uint64_t bloodcast_drag_out(uint64_t kind, uint64_t picture, const uint8_t *what_, size_t what_len, const uint8_t *name_, size_t name_len, const float *box, size_t count) {
    HWND window = bc_palette();
    int button = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
    if (!window || !(GetAsyncKeyState(button) & 0x8000) || !ready_to_drag()) return 0;
    char *what = text_of(what_, what_len), *name = text_of(name_, name_len);
    bool missing = false;
    IDataObject *data = data_for(kind, picture, what, name, &missing);
    uint64_t began = data ? 1 : missing ? 2 : 0;
    if (data) {
        if (kind == LOAD_TEXT || kind == LOAD_LINK) draw_card(data, name, window);
        ReleaseCapture();
        DWORD did = DROPEFFECT_NONE;
        HRESULT how = SHDoDragDrop(window, data, NULL, DROPEFFECT_COPY | DROPEFFECT_LINK, &did);
        drag_over = how == DRAGDROP_S_DROP && did != DROPEFFECT_NONE ? 1 : 2;
        if (kind == LOAD_PICTURE) {
            if (drag_over == 1) dropped_at = GetTickCount64();
            else remove_dropped();
        }
        IDataObject_Release(data);
    }
    free(what), free(name);
    return began;
}

// How the drag ended, once: 1 somebody took it, 2 nobody did, 0 when that was told already.
uint64_t bloodcast_drag_end(void) {
    uint64_t end = drag_over;
    drag_over = 0;
    return end;
}

// Before Bloodcast quits: whoever a copied picture was dropped on gets three seconds to read it.
void bloodcast_drag_finish(void) {
    if (!dropped) return;
    ULONGLONG since = GetTickCount64() - dropped_at;
    if (since < 3000) Sleep((DWORD)(3000 - since));
    remove_dropped();
}
