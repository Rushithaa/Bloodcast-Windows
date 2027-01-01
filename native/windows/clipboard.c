// The clipboard: what was copied, pictures and looks that are kept in memory, and what Bloodcast puts on it. An app may only promise what
// it copies, and hand it over when somebody reads it. When it hangs, whoever reads waits. So reading never happens on the main thread.
#include "host.h"
#include <bcrypt.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdatomic.h>
#include <stdio.h>
#include <wchar.h>

// After this long, in milliseconds, somebody who waits for a copy is told that it does not come. What nobody came for stays so long. And so
// late an app may still mark what it copied.
enum { LONGEST_WAIT = 1000, UNWANTED = 5000, LATE_MARK = 3000 };
// A larger text or picture would take gigabytes of memory on its way.
enum { MOST_BYTES = 64 << 20, MOST_DOTS = 100000000, MOST_STYLED = 100000 };

static DWORD main_thread;

// Ends the main thread's wait for something to do. From any thread.
static void wake(void) { if (main_thread) PostThreadMessageW(main_thread, WM_NULL, 0, 0); }

// From the main thread.
static bool begin_thread(DWORD (WINAPI *work)(void *), void *with) {
    main_thread = GetCurrentThreadId();
    HANDLE thread = CreateThread(NULL, 0, work, with, 0, NULL);
    if (thread) CloseHandle(thread);
    return thread != NULL;
}

typedef struct { char *data; size_t len, room; } Bytes;

static bool add_bytes(Bytes *to, const void *bytes, size_t len) {
    if (to->len + len + 1 > to->room) {
        size_t room = (to->len + len + 1) * 2;
        char *more = realloc(to->data, room);
        if (!more) return false;
        to->data = more, to->room = room;
    }
    if (len) memcpy(to->data + to->len, bytes, len);
    to->data[to->len += len] = 0;
    return true;
}

// As UTF-8, with a line feed at the end of each line, whatever it had there. To free.
static char *lines_of(const wchar_t *text, size_t *len) {
    char *out = bc_utf8(text, len);
    size_t n = 0;
    for (size_t i = 0; out && i < *len; i++) {
        if (out[i] != '\r') out[n++] = out[i];
        else if (out[i + 1] != '\n') out[n++] = '\n';
    }
    if (out) out[*len = n] = 0;
    return out;
}

// --- Kinds

enum { KIND_PNG, KIND_HTML, KIND_RTF, KIND_LINK, KIND_EFFECT, KIND_CUSTOM, KIND_NO_MONITOR, KIND_IGNORE, KIND_HISTORY, KIND_CLOUD, KINDS };

static UINT kind(int which) {
    static const wchar_t *const names[KINDS] = {
        L"PNG", L"HTML Format", L"Rich Text Format", L"UniformResourceLocatorW", L"Preferred DropEffect", L"Chromium Web Custom MIME Data Format",
        L"ExcludeClipboardContentFromMonitorProcessing", L"Clipboard Viewer Ignore", L"CanIncludeInClipboardHistory", L"CanUploadToCloudClipboard",
    };
    static _Atomic UINT known[KINDS];
    UINT is = known[which];
    if (!is) known[which] = is = RegisterClipboardFormatW(names[which]);
    return is;
}

static bool open_within(HWND window, DWORD ms) {
    for (ULONGLONG until = GetTickCount64() + ms; !OpenClipboard(window); Sleep(5)) if (GetTickCount64() >= until) return false;
    return true;
}

// What the open clipboard has of a kind, to free, with a zero character behind it. NULL when there is none or it is too large.
static void *taken(UINT format, size_t most, size_t *len) {
    *len = 0;
    HANDLE from = IsClipboardFormatAvailable(format) ? GetClipboardData(format) : NULL;
    size_t size = from ? GlobalSize(from) : 0;
    const void *bytes = size && size <= most ? GlobalLock(from) : NULL;
    uint8_t *out = bytes ? malloc(size + 2) : NULL;
    if (out) {
        memcpy(out, bytes, size);
        out[size] = out[size + 1] = 0;
        *len = size;
    }
    if (bytes) GlobalUnlock(from);
    return out;
}

// --- What is on it, by number

static SRWLOCK lock = SRWLOCK_INIT;
// The system's number for the last change that was looked at, and ours, which stays when an app only hands over what it promised or marks
// late what it copied.
static DWORD seen;
static int64_t count;
static bool secret, unsure, reading;
static UINT seen_formats[128], seen_format_count;
static HWND seen_owner;
static ULONGLONG seen_at;
// While it is lent to an app, see selected.inc: the stamp of what was on it.
static int64_t lent;

// Whether its owner wants nobody to keep it. Sets `unsure` when that is not known because another app has it open.
static bool is_marked(void) {
    unsure = false;
    if (IsClipboardFormatAvailable(kind(KIND_NO_MONITOR)) || IsClipboardFormatAvailable(kind(KIND_IGNORE))) return true;
    if (!IsClipboardFormatAvailable(kind(KIND_HISTORY))) return false;
    if (!open_within(NULL, 20)) return unsure = true;
    size_t len;
    DWORD may = 0, *said = taken(kind(KIND_HISTORY), 64, &len);
    if (said && len >= sizeof may) memcpy(&may, said, sizeof may);
    free(said);
    CloseClipboard();
    return !may;
}

// Whether what is on it now is what was there before, with more kinds of it.
static bool has_grown(const UINT *now, UINT n) {
    if (n <= seen_format_count || GetClipboardOwner() != seen_owner || GetTickCount64() - seen_at > LATE_MARK) return false;
    for (UINT i = 0, k; i < seen_format_count; i++) {
        for (k = 0; k < n && now[k] != seen_formats[i]; k++) {}
        if (k == n) return false;
    }
    return true;
}

// Counts the changes of the clipboard. Negative while its owner marks the content as secret.
int64_t bloodcast_clipboard_stamp(void) {
    AcquireSRWLockExclusive(&lock);
    DWORD now = GetClipboardSequenceNumber();
    // Nobody can copy anything while it is being read.
    if (!lent && !reading && now && (now != seen || unsure)) {
        UINT formats[128], n = 0;
        if (!GetUpdatedClipboardFormats(formats, 128, &n)) n = 0;
        bool was = secret;
        secret = is_marked();
        if (now != seen) {
            if (!(secret && !was && has_grown(formats, n))) count = (int64_t)now + 1;
            memcpy(seen_formats, formats, n * sizeof *formats);
            seen_format_count = n;
            seen_owner = GetClipboardOwner();
            seen_at = GetTickCount64();
            seen = now;
        }
    }
    int64_t stamp = lent ? lent : secret ? -count : count;
    ReleaseSRWLockExclusive(&lock);
    return stamp;
}

// Whether this process may not use the clipboard, as in a service.
uint64_t bloodcast_clipboard_denied(void) {
    if (GetClipboardSequenceNumber()) return 0;
    if (!OpenClipboard(NULL)) return 1;
    CloseClipboard();
    return 0;
}

// --- Copied pictures and looks, kept in memory alone

typedef struct { uint64_t id; uint8_t *bytes; size_t len; } Picture;
static Picture *pictures;
static size_t picture_count;

static uint64_t id_of(const uint8_t *bytes, size_t len) {
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < len; i++) h = (h ^ bytes[i]) * 1099511628211ull;
    return h >> 1 ? h >> 1 : 1; // It has to fit where Blood keeps signed numbers.
}

const uint8_t *bloodcast_picture(uint64_t id, size_t *len) {
    for (size_t i = 0; i < picture_count; i++) {
        if (pictures[i].id != id) continue;
        *len = pictures[i].len;
        return pictures[i].bytes;
    }
    return NULL;
}

// Takes over `bytes`. Returns 0 when there is no memory for it.
static uint64_t keep_picture(uint8_t *bytes, size_t len) {
    uint64_t id = id_of(bytes, len);
    size_t had;
    if (bloodcast_picture(id, &had)) {
        free(bytes);
        return id;
    }
    Picture *more = realloc(pictures, (picture_count + 1) * sizeof *more);
    if (!more) {
        free(bytes);
        return 0;
    }
    pictures = more;
    pictures[picture_count++] = (Picture){ id, bytes, len };
    return id;
}

// Goes through numbers with spaces between them. 0 at their end.
static uint64_t next_id(const uint8_t **at, const uint8_t *end) {
    while (*at < end && (**at < '0' || **at > '9')) (*at)++;
    uint64_t id = 0;
    for (; *at < end && **at >= '0' && **at <= '9'; (*at)++) id = id * 10 + (**at - '0');
    return id;
}

// Lets go of every picture but those in `keep`, numbers separated by spaces. A 0 among them is none.
void bloodcast_pictures_keep(const uint8_t *keep, size_t len) {
    size_t left = 0;
    for (size_t i = 0; i < picture_count; i++) {
        const uint8_t *at = keep, *end = keep + len;
        bool kept = false;
        while (at < end && !kept) kept = next_id(&at, end) == pictures[i].id;
        if (kept) pictures[left++] = pictures[i];
        else free(pictures[i].bytes);
    }
    picture_count = left;
}

#include "dots.inc"
#include "copied.inc"
#include "copying.inc"
#include "selected.inc"
#include "own_file.inc"
#include "kept_copies.inc"
#include "texts.inc"
