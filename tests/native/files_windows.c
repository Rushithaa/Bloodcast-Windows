// Finds, opens, reveals, trashes and drags files on Windows, all of them made here in a folder of its own at home. It needs a desktop.
#include "../../native/windows/files.c"

static int bad;
static void check(const char *what, bool ok) { printf("%s files: %s\n", ok ? "ok  " : "FAIL", what), fflush(stdout), bad |= !ok; }

static char folder[1024], out[1 << 21];
static const uint8_t *b(const char *text) { return (const uint8_t *)text; }
#define B(text) b(text), strlen(text)
#define INTO (uint8_t *)out, sizeof out - 1

static const char *in(const char *name) {
    static char paths[8][1200];
    static int at;
    char *path = paths[at++ & 7];
    snprintf(path, sizeof paths[0], "%s/%s", folder, name);
    return path;
}

static void make(const char *name, const void *bytes, size_t len) {
    wchar_t *wide = long_path(in(name));
    HANDLE f = CreateFileW(wide, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD wrote = 0;
    if (f == INVALID_HANDLE_VALUE || !WriteFile(f, bytes, (DWORD)len, &wrote, NULL)) printf("no %s\n", name), exit(2);
    CloseHandle(f), free(wide);
}
static void make_text(const char *name, const char *text) { make(name, text, strlen(text)); }
static void make_folder(const char *name) { wchar_t *wide = long_path(in(name)); CreateDirectoryW(wide, NULL), free(wide); }

static void remove_all(const char *path) {
    Text all = {};
    addf(&all, "%s/*", path);
    wchar_t *wide = long_path(all.data);
    WIN32_FIND_DATAW e;
    HANDLE dir = FindFirstFileW(wide, &e);
    free(wide);
    if (dir != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(e.cFileName, L".") || !wcscmp(e.cFileName, L"..")) continue;
            char *name = bc_utf8(e.cFileName, NULL);
            all.len = 0, addf(&all, "%s/%s", path, name), free(name);
            if (e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) remove_all(all.data);
            else wide = long_path(all.data), DeleteFileW(wide), free(wide);
        } while (FindNextFileW(dir, &e));
        FindClose(dir);
    }
    wide = long_path(path), RemoveDirectoryW(wide), free(wide), free(all.data);
}

static uint64_t put(uint64_t n) { out[n < sizeof out ? n : 0] = 0; return n; }

// Asks until there is an answer, as Bloodcast does each time it draws.
#define SOON(call) ({ uint64_t n_ = 0; for (int i_ = 0; i_ < 1500 && !(n_ = put(call)); i_++) Sleep(10); n_; })

static bool waits_for(const char *query, const char *kind, const char *place, const char *what, const char *wanted, DWORD *took) {
    char ask[2000];
    snprintf(ask, sizeof ask, "%s\n%s\n%s\n0\n%s", what, kind, place, query);
    ULONGLONG from = GetTickCount64();
    bloodcast_look_for(B(ask));
    bool found_it = false;
    for (int quiet = 0; quiet < 1500 && !found_it; quiet++) {
        if (put(bloodcast_found(INTO))) found_it = strstr(out, wanted) != NULL;
        else Sleep(10);
    }
    if (took) *took = (DWORD)(GetTickCount64() - from);
    return found_it;
}
// Waits for the last answer, which has to lack `name`.
static bool never_finds(const char *query, const char *kind, const char *place, const char *name) {
    char ask[2000];
    snprintf(ask, sizeof ask, "files\n%s\n%s\n0\n%s", kind, place, query);
    bloodcast_look_for(B(ask));
    bool any = false;
    for (int quiet = 0; quiet < (any ? 100 : 1500); quiet++) {
        if (put(bloodcast_found(INTO))) { any = true, quiet = 0; if (strstr(out, name)) return false; } else Sleep(10);
    }
    return any;
}

// --- A window to drag to

static HWND palette, target;
static char got_text[200], got_file[MAX_PATH * 3];
static DWORD offered;
static volatile LONG drops;

static HRESULT STDMETHODCALLTYPE t_is(IDropTarget *t, REFIID id, void **o) { bool is = IsEqualIID(id, &IID_IUnknown) || IsEqualIID(id, &IID_IDropTarget); *o = is ? t : NULL; return is ? S_OK : E_NOINTERFACE; }
static ULONG STDMETHODCALLTYPE t_count(IDropTarget *t) { return 1; }
static HRESULT STDMETHODCALLTYPE t_enter(IDropTarget *t, IDataObject *d, DWORD k, POINTL p, DWORD *e) { offered = *e; *e = DROPEFFECT_COPY; return S_OK; }
static HRESULT STDMETHODCALLTYPE t_over(IDropTarget *t, DWORD k, POINTL p, DWORD *e) { *e = DROPEFFECT_COPY; return S_OK; }
static HRESULT STDMETHODCALLTYPE t_leave(IDropTarget *t) { return S_OK; }
static HRESULT STDMETHODCALLTYPE t_drop(IDropTarget *t, IDataObject *d, DWORD k, POINTL p, DWORD *e) {
    FORMATETC text = { CF_UNICODETEXT, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL }, files = { CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM m;
    if (SUCCEEDED(IDataObject_GetData(d, &text, &m))) {
        char *is = bc_utf8(GlobalLock(m.hGlobal), NULL);
        snprintf(got_text, sizeof got_text, "%s", is), free(is), GlobalUnlock(m.hGlobal), ReleaseStgMedium(&m);
    }
    if (SUCCEEDED(IDataObject_GetData(d, &files, &m))) {
        wchar_t path[MAX_PATH] = L"";
        DragQueryFileW((HDROP)m.hGlobal, 0, path, MAX_PATH);
        char *is = bc_utf8_path(path, NULL);
        snprintf(got_file, sizeof got_file, "%s", is), free(is), ReleaseStgMedium(&m);
    }
    *e = DROPEFFECT_COPY;
    InterlockedIncrement(&drops);
    return S_OK;
}
static IDropTargetVtbl t_calls = { t_is, t_count, t_count, t_enter, t_over, t_leave, t_drop };
static IDropTarget takes = { &t_calls };

static HWND window_at(const wchar_t *title, int x) {
    HWND w = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", title, WS_POPUP | WS_VISIBLE | WS_BORDER | SS_NOTIFY, x, 100, 200, 200, NULL, NULL, NULL, NULL);
    UpdateWindow(w);
    return w;
}
static DWORD WINAPI be_target(void *ready) {
    OleInitialize(NULL);
    target = window_at(L"Target", 500);
    RegisterDragDrop(target, &takes);
    SetEvent(ready);
    for (MSG m; GetMessageW(&m, NULL, 0, 0) > 0;) DispatchMessageW(&m);
    return 0;
}
static void mouse(DWORD how) { INPUT i = { .type = INPUT_MOUSE, .mi.dwFlags = how }; SendInput(1, &i, sizeof i); }
static DWORD WINAPI carry(void *to) {
    for (int i = 0; i <= 10; i++) Sleep(60), SetCursorPos(200 + (int)(intptr_t)to * i / 10, 200 + (i & 1)), mouse(MOUSEEVENTF_MOVE);
    Sleep(200), mouse(MOUSEEVENTF_LEFTUP);
    return 0;
}
static void let_pass(int ms) { for (ULONGLONG end = GetTickCount64() + (ULONGLONG)ms; GetTickCount64() < end; Sleep(5)) for (MSG m; PeekMessageW(&m, NULL, 0, 0, PM_REMOVE);) DispatchMessageW(&m); }

// Presses on the palette, drags by `by` pixels and lets go. Returns what `bloodcast_drag_out` said.
static uint64_t drag(uint64_t kind, uint64_t picture, const char *what, const char *name, int by) {
    SetCursorPos(200, 200), let_pass(50), mouse(MOUSEEVENTF_LEFTDOWN), let_pass(100);
    *got_text = *got_file = 0, offered = 0;
    HANDLE hand = CreateThread(NULL, 0, carry, (void *)(intptr_t)by, 0, NULL);
    float box[6] = { 0, 0, 100, 40, 10, 10 };
    bloodcast_drag_near(B(what), 0, 1);
    uint64_t how = bloodcast_drag_out(kind, picture, B(what), B(name), box, 6);
    WaitForSingleObject(hand, INFINITE), CloseHandle(hand), let_pass(50);
    return how;
}

static const uint8_t png[] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 1, 0, 0, 0, 1, 8, 6, 0, 0, 0, 0x1F, 0x15, 0xC4, 0x89, 0, 0, 0, 13, 'I', 'D', 'A', 'T', 0x78, 0x9C, 0x63, 0xF8, 0xCF, 0xC0, 0xF0, 0x1F, 0, 5, 0, 1, 0xFF, 0x89, 0x99, 0x3D, 0x1D, 0, 0, 0, 0, 'I', 'E', 'N', 'D', 0xAE, 0x42, 0x60, 0x82 };
const uint8_t *bloodcast_picture(uint64_t id, size_t *len) { *len = id == 7 ? sizeof png : 0; return id == 7 ? png : NULL; }

static void dragging(void) {
    HANDLE ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    palette = window_at(L"Bloodcast", 100);
    CloseHandle(CreateThread(NULL, 0, be_target, ready, 0, NULL));
    WaitForSingleObject(ready, 5000);
    float box[6] = {};
    check("nothing is dragged once the button is up", bloodcast_drag_out(LOAD_TEXT, 0, B("x"), B("x"), box, 6) == 0);
    const char *file = in("budget.txt");
    check("a file is dragged", drag(LOAD_FILES, 0, file, "budget.txt", 400) == 1 && bloodcast_drag_end() == 1 && !_stricmp(got_file, file));
    check("the end of a drag is told once", bloodcast_drag_end() == 0);
    check("a file is never moved", offered && !(offered & DROPEFFECT_MOVE) && is_there(file));
    check("text is dragged", drag(LOAD_TEXT, 0, "na\xC3\xAFve", "na\xC3\xAFve", 400) == 1 && bloodcast_drag_end() == 1 && !strcmp(got_text, "na\xC3\xAFve"));
    check("a link is dragged", drag(LOAD_LINK, 0, "https://example.com/", "Example", 400) == 1 && bloodcast_drag_end() == 1 && !strcmp(got_text, "https://example.com/"));
    check("a copied picture is dragged as a file", drag(LOAD_PICTURE, 7, "", "Picture", 400) == 1 && bloodcast_drag_end() == 1 && strstr(got_file, "Picture.png") && is_there(got_file));
    char dropped_file[sizeof got_file];
    strcpy_s(dropped_file, sizeof dropped_file, got_file);
    bloodcast_drag_finish();
    check("the file of a picture goes when Bloodcast quits", *dropped_file && !is_there(dropped_file));
    check("a file that is gone is not dragged", drag(LOAD_FILES, 0, in("gone.txt"), "gone", 400) == 2);
    check("nobody takes what is let go over the palette", drag(LOAD_TEXT, 0, "x", "x", 10) == 1 && bloodcast_drag_end() == 2);
    DestroyWindow(palette), PostMessageW(target, WM_CLOSE, 0, 0);
}

// --- Windows that opened

static HWND shown_window;
static wchar_t shown_title[200];
static BOOL CALLBACK has_title(HWND w, LPARAM part) {
    if (IsWindowVisible(w) && GetWindowTextW(w, shown_title, 200) && wcsstr(shown_title, (const wchar_t *)part)) return shown_window = w, FALSE;
    return TRUE;
}
static bool shows(const wchar_t *part) {
    shown_window = NULL;
    for (int i = 0; i < 150 && !shown_window; i++) EnumWindows(has_title, (LPARAM)part), Sleep(shown_window ? 0 : 100);
    bool did = shown_window != NULL;
    if (did) Sleep(300), PostMessageW(shown_window, WM_CLOSE, 0, 0), Sleep(500);
    return did;
}

static const char *line_at(const char *text, int n) { while (n-- && text) text = strchr(text, '\n'), text = text ? text + 1 : NULL; return text ? text : ""; }

int main(void) {
    SetConsoleOutputCP(CP_UTF8);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    snprintf(folder, sizeof folder, "%s/Bloodcast test %lu", home_dir(), GetCurrentProcessId());
    wchar_t *wide = long_path(folder);
    CreateDirectoryW(wide, NULL), free(wide);
    DWORD took;

    make_text("budget.txt", "papaya and money"), make_text("budget caf\xC3\xA9.txt", "nothing"), make_text("zqxplan.pdf", "no pdf"), make_text("zqxplan.md", "a mangosteen"), make("zqxplan.png", png, sizeof png);
    make("Screenshot 2026-12-24 101500.png", png, sizeof png);
    make_folder("zqxfolder"), make_text("zqxfolder/zqxinner.txt", "deep"), make_folder("node_modules"), make_text("node_modules/zqxhidden.txt", "x");

    // Dates
    TIME_ZONE_INFORMATION zone;
    DWORD summer = GetTimeZoneInformation(&zone);
    int64_t offset = -60ll * (zone.Bias + (summer == TIME_ZONE_ID_DAYLIGHT ? zone.DaylightBias : summer == TIME_ZONE_ID_STANDARD ? zone.StandardBias : 0));
    check("the offset to UTC is the one of the system", bloodcast_utc_offset() == offset);
    put(bloodcast_date_words(B("de-DE"), INTO));
    check("months have the names of the language", strstr(line_at(out, 0), "Dezember\n") && !strncmp(line_at(out, 2), "Sonntag\t", 8));
    int lines = 1;
    for (char *c = out; *c; c++) lines += *c == '\n';
    check("there are nine lines of date words", lines == 9);
    put(bloodcast_date_words(B("fa-IR"), INTO));
    check("the twelfth month in Iran is December", strstr(line_at(out, 0), "\xD8\xAF\xD8\xB3\xD8\xA7\xD9\x85\xD8\xA8\xD8\xB1\n"));
    check("a language that is not known has no date words", bloodcast_date_words(B("xx-XX"), INTO) == 0);
    check("the language of the system has date words", bloodcast_date_words(NULL, 0, INTO) > 100);

    // Finding
    bloodcast_own_list(1);
    check("a file is found by a part of its name", waits_for("zqxplan", "-", "home", "files", "/zqxplan.pdf\t", &took));
    printf("     files: found after %lu ms\n", took);
    check("the same again, from the list", waits_for("zqxpla", "-", "home", "files", "/zqxplan.md\t", &took) && took < 1000);
    printf("     files: found after %lu ms\n", took);
    check("accents need not be typed", waits_for("budget cafe", "-", "home", "files", "/budget caf\xC3\xA9.txt\t", NULL));
    check("a folder is found", waits_for("zqxfolder", "d", "home", "files", "/zqxfolder\t", NULL));
    check("a file in a folder is found", waits_for("zqxinner", "-", "home", "files", "/zqxfolder/zqxinner.txt\t", NULL));
    check("what a tool keeps is not", never_finds("zqxhidden", "-", "home", "zqxhidden.txt"));
    check("only the kind that is asked for", waits_for("zqxplan", "i", "home", "files", "/zqxplan.png\t", NULL) && !strstr(out, "zqxplan.pdf") && never_finds("zqxplan", "i", "home", "zqxplan.md"));
    check("text in a file is found", waits_for("mangosteen", "w", "home", "files", "/zqxplan.md\t", NULL));
    Text left_out = {};
    addf(&left_out, "home\x1F%s/zqxfolder", folder);
    check("a folder that is left out stays out", never_finds("zqxinner", "-", left_out.data, "zqxinner.txt"));
    check("a screenshot is found by its name", waits_for("", "-", "home", "screenshots", "/Screenshot 2026-12-24 101500.png\t", NULL));
    check("the whole computer is searched", waits_for("zqxplan", "-", "mac", "files", "/zqxplan.pdf\t", &took));
    printf("     files: found after %lu ms\n", took);
    bloodcast_look_for(NULL, 0), Sleep(300);
    check("nothing is told once nobody asks", bloodcast_found(INTO) == 0);

    // Apps
    ULONGLONG from = GetTickCount64();
    put(bloodcast_installed_apps(INTO));
    printf("     files: apps listed after %llu ms, such as %.*s\n", GetTickCount64() - from, (int)strcspn(out, "\n"), out);
    lines = 0;
    bool whole = true;
    for (char *l = out; *l; lines++) { char *end = l + strcspn(l, "\n"), *tab = memchr(l, '\t', (size_t)(end - l)); whole &= tab && tab > l && tab + 1 < end; l = *end ? end + 1 : end; }
    check("apps are listed with a name and a path", lines > 3 && whole);
    bloodcast_look_for_apps();
    uint64_t far_apps = SOON(bloodcast_apps_found(INTO));
    check("more apps are told when they are asked for", far_apps > 0);
    wchar_t windows[MAX_PATH];
    GetWindowsDirectoryW(windows, MAX_PATH);
    char *system = bc_utf8_path(windows, NULL);
    Text notepad = {};
    addf(&notepad, "%s/System32/notepad.exe", system);
    put(bloodcast_app_name(B(notepad.data), INTO));
    check("an app has a name", !_stricmp(out, "Notepad"));

    // Facts
    bloodcast_facts_soon();
    SOON(bloodcast_file_facts(B(in("budget.txt")), INTO));
    check("a file has facts", strstr(out, "Where\t~/Bloodcast test") && strstr(out, "Kind\t") && strstr(out, "Size\t16 ") && strstr(out, "Changed\t"));
    SOON(bloodcast_file_facts(B(in("Screenshot 2026-12-24 101500.png")), INTO));
    check("a picture has dimensions", strstr(out, "Dimensions\t1 \xC3\x97 1"));
    SOON(bloodcast_file_facts(B(in("gone.txt")), INTO));
    check("a file that is gone says so", !strcmp(out, "gone\t1"));
    SOON(bloodcast_openers(B(in("budget.txt")), INTO));
    printf("     files: text is opened by %.*s\n", (int)strcspn(out, "\n"), out);
    check("apps open a text", strchr(out, '\t') != NULL);
    SOON(bloodcast_openers(B("https:"), INTO));
    printf("     files: a web page is opened by %.*s\n", (int)strcspn(out, "\n"), out);
    check("browsers are told", strchr(out, '\t') != NULL);
    check("a file is there, and one that is gone is not", bloodcast_file_ready(0, B(in("budget.txt"))) == 1 && bloodcast_file_ready(0, B(in("gone.txt"))) == 2);
    Text two = {};
    addf(&two, "%s\n%s", in("budget.txt"), in("gone.txt"));
    check("one of several that is gone counts", bloodcast_file_ready(2, B(two.data)) == 2);
    Text typed = {};
    addf(&typed, "%s/ZQXFOLDER/../BUDGET.TXT\n%s/gone.txt\n", folder, folder);
    SOON(bloodcast_real_paths(B(typed.data), INTO));
    Text led = {};
    addf(&led, "%s\n\n", in("budget.txt"));
    check("a path leads to the file itself, and one that is gone nowhere", !strcmp(out, led.data));

    // Trash
    make_text("to trash.txt", "x"), make_folder("trash folder"), make_text("trash folder/in.txt", "x");
    check("a file goes to the Recycle Bin", bloodcast_trash(B(in("to trash.txt"))) && !is_there(in("to trash.txt")));
    check("a folder does too", bloodcast_trash(B(in("trash folder"))) && !is_there(in("trash folder")));
    check("a file that is gone cannot", bloodcast_trash(B(in("gone.txt"))) == 0);
    HANDLE held = CreateFileW(wide = long_path(in("budget.txt")), GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    check("a file in use stays", bloodcast_trash(B(in("budget.txt"))) == 0 && is_there(in("budget.txt")));
    CloseHandle(held), free(wide);

    // Opening
    check("what is gone is not opened", !bloodcast_open(0, B(in("gone.txt"))) && !bloodcast_open_with(B(in("gone.txt")), B(notepad.data)) && !bloodcast_reveal(B(in("gone.txt"))));
    check("no app takes such a link", !bloodcast_open(0, B("zqxscheme:hello")));
    check("a file opens", bloodcast_open(0, B(in("budget.txt"))) && shows(L"budget"));
    check("a file opens as text", bloodcast_open(1, B(in("zqxplan.md"))) && shows(L"zqxplan"));
    check("a file opens in an app", bloodcast_open_with(B(in("budget caf\xC3\xA9.txt")), B(notepad.data)) && shows(L"budget caf"));
    check("a folder opens", bloodcast_open(0, B(in("zqxfolder"))) && shows(L"zqxfolder"));
    check("a file is revealed", bloodcast_reveal(B(in("zqxfolder/zqxinner.txt"))) && shows(L"zqxfolder"));
    bloodcast_step_aside();
    check("there is no list of single settings", bloodcast_places(NULL, 0, INTO) == 0);

    // Meanings
    make_folder("dict");
    SetEnvironmentVariableW(L"WNSEARCHDIR", L"Z:/none");
    char *any = wordnet();
    if (!any) check("without WordNet there is a tab alone", put(bloodcast_meaning(B("goose"), INTO)) == 1 && *out == '\t');
    free(any);
    make_text("dict/index.noun", "goose n 1 0 1 1 00000000  \n"), make_text("dict/noun.exc", "geese goose\n");
    make_text("dict/data.noun", "00000000 05 n 01 goose 0 000 | web-footed bird; \"a goose ate it\"  \n");
    for (const char *const *p = (const char *const[]){ "verb", "adj", "adv", NULL }; *p; p++) { char name[40]; snprintf(name, 40, "dict/index.%s", *p), make_text(name, "zz v 0 0 0 0\n"); }
    wide = bc_wide_path(in("dict"), strlen(in("dict"))), SetEnvironmentVariableW(L"WNSEARCHDIR", wide), free(wide);
    put(bloodcast_meaning(B("geese"), INTO));
    check("WordNet knows what geese are", !strcmp(out, "noun\tgoose\tweb-footed bird\n"));
    check("and not every word", put(bloodcast_meaning(B("zqx"), INTO)) == 0);

    dragging();
    remove_all(folder);
    check("nothing is left behind", !is_there(folder));
    return bad;
}
