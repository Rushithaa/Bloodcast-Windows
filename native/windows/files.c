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

#include "finding.inc"

#include "installed.inc"

#include "facts.inc"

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

#include "meaning.inc"
