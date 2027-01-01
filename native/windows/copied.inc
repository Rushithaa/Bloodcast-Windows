// Reading what was copied. Part of clipboard.c.

// What is on the clipboard under one stamp. It belongs to the thread that reads it until it is `done`, but for its look, which is there
// once it is `styled`. Whoever is last to need it frees it.
typedef struct {
    _Atomic int users;
    int64_t stamp;
    DWORD number;
    uint64_t most;
    ULONGLONG since;
    char *files, *text;
    uint8_t *picture, *style;
    size_t files_len, text_len, picture_len, style_len;
    UINT w, h;
    _Atomic bool done, styled;
} Copied;

// The last one that was asked for. Only the main thread has it.
static Copied *copied;

static void done_with(Copied *c) {
    if (!c || atomic_fetch_sub(&c->users, 1) > 1) return;
    free(c->files), free(c->text), free(c->picture), free(c->style), free(c);
}

static void drop_copied(void) {
    done_with(copied);
    copied = NULL;
}

static bool has_picture(void) { return IsClipboardFormatAvailable(kind(KIND_PNG)) || IsClipboardFormatAvailable(CF_DIB); }

// An app may add a file to a picture, but then there is no text, and the file is soon gone. Explorer has files alone.
static bool has_files(void) { return IsClipboardFormatAvailable(CF_HDROP) && (IsClipboardFormatAvailable(CF_UNICODETEXT) || !has_picture()); }

// The paths of files, with a line feed between them, or `after` 0 a zero byte after each. To free.
static char *files_in(HDROP drop, char after, size_t *len) {
    Bytes all = {};
    for (UINT i = 0, n = DragQueryFileW(drop, UINT_MAX, NULL, 0); i < n; i++) {
        UINT size = DragQueryFileW(drop, i, NULL, 0);
        wchar_t *path = calloc((size_t)size + 1, sizeof *path);
        if (!path) break;
        DragQueryFileW(drop, i, path, size + 1);
        size_t one_len;
        char *one = bc_utf8_path(path, &one_len);
        if (one && one_len) {
            if (after && all.len) add_bytes(&all, &after, 1);
            add_bytes(&all, one, one_len);
            if (!after) add_bytes(&all, "", 1);
        }
        free(one), free(path);
    }
    *len = all.len;
    return all.data;
}

static void take_picture(Copied *c) {
    size_t len = 0;
    uint8_t *png = taken(kind(KIND_PNG), MOST_BYTES, &len);
    if (!png || !is_png(png, len)) {
        free(png);
        // The system makes either bitmap of the other, and then it comes later. The one that the app gave is the better one.
        UINT first = 0;
        for (UINT f = 0; !first && (f = EnumClipboardFormats(f));) if (f == CF_DIB || f == CF_DIBV5 || f == CF_BITMAP) first = f;
        uint8_t *dib = first ? taken(first == CF_DIBV5 ? CF_DIBV5 : CF_DIB, (size_t)MOST_DOTS * 4 + 4096, &len) : NULL;
        png = dib ? png_of_bitmap(dib, len, &len) : NULL;
        free(dib);
    }
    if (!png || !is_png(png, len) || len > c->most) {
        free(png);
        return;
    }
    c->picture = png, c->picture_len = len;
    c->w = big(png + 16), c->h = big(png + 20);
}

// How a text looks: eight bytes with the length of its HTML, that, and then its RTF. A long text is only a text.
static void take_style(Copied *c) {
    if (!c->text_len || c->text_len > MOST_STYLED) return;
    size_t html_len, rtf_len;
    char *html = taken(kind(KIND_HTML), MOST_BYTES, &html_len), *rtf = taken(kind(KIND_RTF), MOST_BYTES, &rtf_len);
    // The room for it may be larger than it is.
    uint64_t size = html ? strnlen(html, html_len) : 0;
    if (rtf) rtf_len = strnlen(rtf, rtf_len);
    size_t len = sizeof size + size + rtf_len;
    uint8_t *both = len > sizeof size ? malloc(len) : NULL;
    if (both) {
        memcpy(both, &size, sizeof size);
        if (html) memcpy(both + sizeof size, html, size);
        if (rtf) memcpy(both + sizeof size + size, rtf, rtf_len);
        c->style = both, c->style_len = len;
    }
    free(html), free(rtf);
}

static DWORD WINAPI read_all(void *data) {
    Copied *c = data;
    bool com = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    bool open = open_within(NULL, 5 * LONGEST_WAIT), same = false;
    if (open) {
        AcquireSRWLockExclusive(&lock);
        // What came since may be a secret.
        same = reading = !lent && GetClipboardSequenceNumber() == c->number && seen == c->number && !secret;
        ReleaseSRWLockExclusive(&lock);
    }
    if (same && has_files()) {
        HDROP drop = GetClipboardData(CF_HDROP);
        if (drop) c->files = files_in(drop, '\n', &c->files_len);
    } else if (same) {
        size_t len;
        wchar_t *text = taken(CF_UNICODETEXT, MOST_BYTES, &len);
        // A picture from a page brings its address along.
        if ((!text || !*text) && !has_picture()) free(text), text = taken(kind(KIND_LINK), MOST_BYTES, &len);
        if (text) c->text = lines_of(text, &c->text_len);
        free(text);
        if (!c->text_len && has_picture() && c->most) take_picture(c);
    }
    c->done = true;
    wake();
    // An app may take its time for this one, and only the history waits for it.
    if (same) take_style(c);
    if (open) {
        AcquireSRWLockExclusive(&lock);
        // An app that hands over what it promised changes the system's number. That is no other copy.
        if (same) seen = GetClipboardSequenceNumber(), reading = false;
        CloseClipboard();
        ReleaseSRWLockExclusive(&lock);
    }
    c->styled = true;
    wake();
    done_with(c);
    if (com) CoUninitialize();
    return 0;
}

// What nobody came for must not stay in memory.
static void CALLBACK look_after(HWND window, UINT message, UINT_PTR timer, DWORD now) {
    (void)window, (void)message, (void)now;
    if (copied && GetTickCount64() - copied->since < UNWANTED) return;
    KillTimer(NULL, timer);
    drop_copied();
}

// Reads the clipboard in the background, for a `stamp` just returned by `bloodcast_clipboard_stamp`: files, else a text, else a
// picture of at most `most` bytes. Returns 1 once the calls below can tell, 0 until then, or 2 when that takes long.
uint64_t bloodcast_clipboard_ready(int64_t stamp, uint64_t most) {
    // A secret is not read at all.
    if (stamp <= 0) return 1;
    if (copied && copied->stamp == stamp && copied->most >= most) return copied->done ? 1 : GetTickCount64() - copied->since > LONGEST_WAIT ? 2 : 0;
    drop_copied();
    // It is another one by now, which the calls below tell.
    if (bloodcast_clipboard_stamp() != stamp || !(copied = calloc(1, sizeof *copied))) return 1;
    copied->users = 2;
    copied->stamp = stamp;
    copied->number = seen;
    copied->most = most;
    copied->since = GetTickCount64();
    if (!begin_thread(read_all, copied)) {
        free(copied);
        copied = NULL;
        return 2;
    }
    static UINT_PTR timer;
    if (timer) KillTimer(NULL, timer);
    timer = SetTimer(NULL, 0, LONGEST_WAIT, look_after);
    return 0;
}

// What was read for `stamp`, or NULL when that is not what is on the clipboard now: it changed or was marked while it was read.
static Copied *copied_for(int64_t stamp) {
    bool same = bloodcast_clipboard_stamp() == stamp;
    if (copied && copied->stamp == stamp && copied->done && same) return copied;
    // One that is still being read may come yet.
    if (copied && copied->done) drop_copied();
    return NULL;
}

// Hands over one of them, once. When it does not fit it only tells how long it is.
static int64_t handed(const char *text, size_t len, uint8_t *out, size_t cap) {
    if (!len) return 0;
    bc_give(text, len, out, cap);
    if (len <= cap) drop_copied();
    return (int64_t)len;
}

// Writes the path of each copied file on a line. Returns the length, which is all when it does not fit, 0 when there are none, or -1
// when it isn't there for this `stamp`, as with the next ones.
int64_t bloodcast_clipboard_files(int64_t stamp, uint8_t *out, size_t cap) {
    Copied *c = copied_for(stamp);
    return c ? handed(c->files, c->files_len, out, cap) : -1;
}

int64_t bloodcast_clipboard_text(int64_t stamp, uint8_t *out, size_t cap) {
    Copied *c = copied_for(stamp);
    return c ? handed(c->text, c->text_len, out, cap) : -1;
}

// Keeps how the copied text looks, beside the pictures, when that takes at most `most` bytes. Writes its number and its bytes, or
// returns -2 while it is still being read.
int64_t bloodcast_clipboard_style(int64_t stamp, uint64_t most, uint8_t *out, size_t cap) {
    Copied *c = copied_for(stamp);
    if (!c) return -1;
    // It is a plain text for one who waited long enough.
    if (!c->styled) return GetTickCount64() - c->since > LONGEST_WAIT ? 0 : -2;
    if (!c->style || c->style_len > most) return 0;
    size_t len = c->style_len;
    uint64_t id = keep_picture(c->style, len);
    c->style = NULL;
    char about[64];
    int n = snprintf(about, sizeof about, "%llu\t%zu", id, len);
    return id ? (int64_t)bc_give(about, (size_t)n, out, cap) : 0;
}

// Keeps the picture on the clipboard. Writes its number, width, height and bytes.
int64_t bloodcast_clipboard_picture(int64_t stamp, uint8_t *out, size_t cap) {
    Copied *c = copied_for(stamp);
    if (!c) return -1;
    if (!c->picture) return 0;
    size_t len = c->picture_len;
    uint64_t id = keep_picture(c->picture, len);
    c->picture = NULL;
    char about[96];
    int n = snprintf(about, sizeof about, "%llu\t%u\t%u\t%zu", id, c->w, c->h, len);
    return id ? handed(about, (size_t)n, out, cap) : 0;
}
