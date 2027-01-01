// What Bloodcast puts on the clipboard. Part of clipboard.c.

typedef struct { UINT format; const void *bytes; size_t len; } Part;
enum { MOST_PARTS = 128 };

// Whose the clipboard is once something is put on it. It has to be a window.
static HWND own_window(void) {
    static HWND window;
    if (!window) window = CreateWindowExW(0, L"STATIC", L"Bloodcast copies", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
    return window;
}

static HGLOBAL global_of(const void *bytes, size_t len) {
    HGLOBAL to = GlobalAlloc(GMEM_MOVEABLE, len ? len : 1);
    void *at = to ? GlobalLock(to) : NULL;
    if (!at) {
        if (to) GlobalFree(to);
        return NULL;
    }
    if (len) memcpy(at, bytes, len);
    GlobalUnlock(to);
    return to;
}

// The marks by which the history of Windows, its cloud, and other apps that keep copies know that they shall not.
static bool mark_open(void) {
    static const int marks[] = { KIND_NO_MONITOR, KIND_IGNORE, KIND_HISTORY, KIND_CLOUD };
    const DWORD no = 0;
    bool ok = true;
    for (int i = 0; i < 4; i++) {
        HGLOBAL g = global_of(&no, sizeof no);
        if (g && SetClipboardData(kind(marks[i]), g)) continue;
        if (g) GlobalFree(g);
        ok = false;
    }
    return ok;
}

// Puts one thing on the clipboard in all its kinds. Returns false with nothing changed when it can't be opened.
static bool put(HWND window, const Part *parts, size_t n, bool hidden) {
    HGLOBAL all[MOST_PARTS];
    size_t made = 0;
    while (made < n && made < MOST_PARTS && (all[made] = global_of(parts[made].bytes, parts[made].len))) made++;
    bool open = made == n && window && open_within(window, LONGEST_WAIT / 2), ok = open && EmptyClipboard();
    // First, so that nobody can see it without them.
    if (ok && hidden) ok = mark_open();
    for (size_t i = 0; ok && i < made; i++) if (SetClipboardData(parts[i].format, all[i])) all[i] = NULL; else ok = false;
    for (size_t i = 0; i < made; i++) if (all[i]) GlobalFree(all[i]);
    if (open) {
        if (!ok) EmptyClipboard();
        CloseClipboard();
    }
    return ok;
}

// A text as the clipboard has it, to free, with its size in bytes.
static wchar_t *wide_lines(const void *text, size_t text_len, size_t *size) {
    wchar_t *from = bc_wide(text, text_len);
    size_t n = from ? wcslen(from) : 0, k = 0;
    wchar_t *out = from ? calloc(2 * n + 1, sizeof *out) : NULL;
    for (size_t i = 0; out && i < n; i++) {
        if (from[i] == '\n' && (!i || from[i - 1] != '\r')) out[k++] = '\r';
        out[k++] = from[i];
    }
    free(from);
    *size = (k + 1) * sizeof *out;
    return out;
}

// Puts a text back on the clipboard with how it looked. Returns 0, with nothing changed, when that is gone. With 0 for a `style` the text
// is a secret: it is marked from the start, where a mark that comes later would leave it to the history of Windows.
uint64_t bloodcast_style_copy(uint64_t style, const uint8_t *text, size_t text_len) {
    size_t len = 0, wide_size;
    const uint8_t *both = style ? bloodcast_picture(style, &len) : NULL;
    uint64_t size = 0;
    if (style) {
        if (!both || len < sizeof size) return 0;
        memcpy(&size, both, sizeof size);
        if (size > len - sizeof size) return 0;
    }
    wchar_t *wide = wide_lines(text, text_len, &wide_size);
    // Both end with a zero there.
    char *ended = calloc(len + 2, 1);
    Part parts[3] = { { CF_UNICODETEXT, wide, wide_size } };
    size_t n = 1, rtf = style ? len - sizeof size - size : 0;
    if (ended && size) {
        memcpy(ended, both + sizeof size, size);
        parts[n++] = (Part){ kind(KIND_HTML), ended, size + 1 };
    }
    if (ended && rtf) {
        memcpy(ended + size + 1, both + sizeof size + size, rtf);
        parts[n++] = (Part){ kind(KIND_RTF), ended + size + 1, rtf + 1 };
    }
    bool ok = wide && ended && put(own_window(), parts, n, !style);
    free(ended), free(wide);
    return ok;
}

// Marks what Bloodcast just copied as a secret, so that apps that keep copies leave it alone.
void bloodcast_mark_secret(void) {
    if (!open_within(own_window(), LONGEST_WAIT / 2)) return;
    DWORD process = 0;
    HWND owner = GetClipboardOwner();
    if (owner) GetWindowThreadProcessId(owner, &process);
    if (!owner || process == GetCurrentProcessId()) mark_open();
    CloseClipboard();
}

// Leaves nothing on it. The history has what was there.
uint64_t bloodcast_clipboard_empty(void) { return put(own_window(), NULL, 0, false); }

// Adds what a picture shows to `parts`, for apps that take no PNG. What is to be freed later goes to `made`.
static size_t add_bitmaps(Part *parts, uint8_t *made[2], const void *bytes, size_t len) {
    UINT w, h;
    size_t n = 0, size, i = 0;
    bool com = SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    uint8_t *dots = dots_of(bytes, len, 0, &w, &h);
    size_t all = dots ? (size_t)w * h : 0;
    while (i < all && dots[i * 4 + 3] == 255) i++;
    // The one with more in it first.
    if (i < all && (made[n] = bitmap_of(dots, w, h, true, &size))) parts[n] = (Part){ CF_DIBV5, made[n], size }, n++;
    if (all && (made[n] = bitmap_of(dots, w, h, false, &size))) parts[n] = (Part){ CF_DIB, made[n], size }, n++;
    free(dots);
    if (com) CoUninitialize();
    return n;
}

// Puts a kept picture back on the clipboard. Returns 0 when it is gone.
uint64_t bloodcast_picture_copy(uint64_t id) {
    size_t len;
    const uint8_t *bytes = bloodcast_picture(id, &len);
    if (!bytes || !is_png(bytes, len)) return 0;
    uint8_t *made[2] = {};
    Part parts[3] = { { kind(KIND_PNG), bytes, len } };
    size_t n = 1 + add_bitmaps(parts + 1, made, bytes, len);
    bool ok = put(own_window(), parts, n, false);
    free(made[0]), free(made[1]);
    return ok;
}

// Everything in a file of at most `most` bytes, to free.
static uint8_t *bytes_of_file(const wchar_t *path, size_t most, size_t *len) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER size;
    uint8_t *out = NULL;
    *len = 0;
    if (f == INVALID_HANDLE_VALUE) return NULL;
    if (GetFileType(f) == FILE_TYPE_DISK && GetFileSizeEx(f, &size) && (uint64_t)size.QuadPart <= most && (out = malloc((size_t)size.QuadPart + 1))) {
        size_t all = (size_t)size.QuadPart;
        DWORD got = 1;
        while (got && *len < all && ReadFile(f, out + *len, (DWORD)(all - *len), &got, NULL)) *len += got;
        out[*len] = 0;
        if (*len != all) free(out), out = NULL;
    }
    CloseHandle(f);
    return out;
}

// Puts files on the clipboard, with the path of each on a line, and for a single image also what is in it, so that it can
// be pasted as either. Returns 0, with nothing changed, when one is gone.
uint64_t bloodcast_file_copy(const uint8_t *path, size_t len) {
    const DROPFILES head = { .pFiles = sizeof head, .fWide = TRUE };
    const DWORD copy = DROPEFFECT_COPY;
    size_t files = 0, words_size = 0, image_len = 0;
    wchar_t *all = bc_wide_path(path, len);
    Bytes drop = {};
    bool ok = all && *all && add_bytes(&drop, &head, sizeof head);
    for (wchar_t *at = all, *end; ok && *at; at = end, files++) {
        wchar_t *stop = wcschr(at, '\n');
        end = stop ? stop + 1 : at + wcslen(at);
        if (stop) *stop = 0;
        ok = GetFileAttributesW(at) != INVALID_FILE_ATTRIBUTES && add_bytes(&drop, at, (wcslen(at) + 1) * sizeof *at);
        if (stop) *stop = '\n';
    }
    char *text = ok && add_bytes(&drop, L"", sizeof(wchar_t)) ? bc_utf8(all, &words_size) : NULL;
    wchar_t *words = text ? wide_lines(text, words_size, &words_size) : NULL;
    uint8_t *image = NULL, *made[2] = {};
    if (words) {
        Part parts[6] = { { CF_HDROP, drop.data, drop.len }, { kind(KIND_EFFECT), &copy, sizeof copy }, { CF_UNICODETEXT, words, words_size } };
        size_t n = 3;
        const wchar_t *end = files == 1 ? wcsrchr(all, '.') : NULL;
        if (end && (!_wcsicmp(end, L".png") || !_wcsicmp(end, L".jpg") || !_wcsicmp(end, L".jpeg") || !_wcsicmp(end, L".bmp"))) image = bytes_of_file(all, MOST_BYTES, &image_len);
        if (image && is_png(image, image_len)) parts[n++] = (Part){ kind(KIND_PNG), image, image_len };
        if (image) n += add_bitmaps(parts + n, made, image, image_len);
        ok = put(own_window(), parts, n, false);
    }
    free(image), free(made[0]), free(made[1]), free(words), free(text), free(drop.data), free(all);
    return ok && words != NULL;
}
