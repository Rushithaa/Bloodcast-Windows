// Meanings of words, and dragging results out. Part of files.c.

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
