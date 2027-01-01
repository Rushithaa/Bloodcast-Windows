// The text and the files that are selected in the app the palette was opened over: read through UI Automation and from Explorer, or copied
// there where the app doesn't tell. Part of clipboard.c.
#include <exdisp.h>
#include <servprov.h>
#include <shobjidl.h>
// In C that header defines its numbers in every file that includes it, and two such files don't link. These are the ones used here.
#define __UIA_PatternIds_MODULE_DEFINED__
#define __UIA_EventIds_MODULE_DEFINED__
#define __UIA_PropertyIds_MODULE_DEFINED__
#define __UIA_TextAttributeIds_MODULE_DEFINED__
#define __UIA_ControlTypeIds_MODULE_DEFINED__
#define __UIA_AnnotationTypes_MODULE_DEFINED__
#define __UIA_StyleIds_MODULE_DEFINED__
#define __UIA_LandmarkTypeIds_MODULE_DEFINED__
#define __UIA_HeadingLevelIds_MODULE_DEFINED__
#define __UIA_ChangeIds_MODULE_DEFINED__
#define __UIA_MetadataIds_MODULE_DEFINED__
#define __UIA_OtherConstants_MODULE_DEFINED__
#include <uiautomationclient.h>
enum { UIA_TextPatternId = 10014, UIA_IsPasswordPropertyId = 30019, UIA_IsTextPatternAvailablePropertyId = 30040 };

// How long an app may take to tell what is selected, in milliseconds, and how long it all may take when it has to copy. How long a copy may
// take, how long the text of it may come after, and for how long a later one is still taken off the clipboard.
enum { PATIENCE = 800, PATIENCE_COPY = 2000, COPY_MAY_TAKE = 400, TEXT_MAY_TAKE = 150, LATE_COPY = 3000 };
enum { MOST_SELECTED = 4 << 20, MOST_AREAS = 32, MOST_ABOVE = 16 };

int64_t bloodcast_target(void);

// What one question found. Whoever is last to need it frees it, so that a late answer goes nowhere.
typedef struct {
    _Atomic int users;
    HWND window;
    ULONGLONG since;
    HANDLE told;
    Bytes text, files;
    // The app doesn't tell, or says that nothing is selected and may be wrong. Or it does not answer at all.
    bool unsure, silent;
    _Atomic bool done;
} Selection;

// The last one. It belongs to the main thread.
static Selection *selection;
static HWND selection_of;

static void done_with_selection(Selection *s) {
    if (!s || atomic_fetch_sub(&s->users, 1) > 1) return;
    CloseHandle(s->told);
    free(s->text.data), free(s->files.data), free(s);
}

static void told(Selection *s) {
    s->done = true;
    SetEvent(s->told);
    wake();
    done_with_selection(s);
}

static BOOL CALLBACK is_window_of(HWND window, LPARAM found) {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (process != (DWORD)((LONG_PTR *)found)[0] || !IsWindowVisible(window) || GetWindow(window, GW_OWNER) || GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
    ((LONG_PTR *)found)[1] = (LONG_PTR)window;
    return FALSE;
}

// The window the palette was opened over, or NULL. The target is a window, or else the number of a process, whose frontmost one it is.
static HWND target_window(void) {
    int64_t target = bloodcast_target();
    LONG_PTR found[2] = { (LONG_PTR)target, 0 };
    HWND window = target > 0xFFFF ? (HWND)(LONG_PTR)target : NULL;
    DWORD process = 0;
    if (target <= 0) return NULL;
    if (!window || !IsWindow(window)) {
        EnumWindows(is_window_of, (LPARAM)found);
        window = (HWND)found[1];
    }
    if (window) GetWindowThreadProcessId(window = GetAncestor(window, GA_ROOT), &process);
    return process == GetCurrentProcessId() ? NULL : window;
}

// --- What the app tells

// What is selected in one text. Returns false when it is none.
static bool selected_in(IUIAutomationElement *element, Bytes *text) {
    IUIAutomationTextPattern *area = NULL;
    IUIAutomationTextRangeArray *ranges = NULL;
    int n = 0;
    if (FAILED(IUIAutomationElement_GetCurrentPatternAs(element, UIA_TextPatternId, &IID_IUIAutomationTextPattern, (void **)&area)) || !area) return false;
    if (SUCCEEDED(IUIAutomationTextPattern_GetSelection(area, &ranges)) && ranges) IUIAutomationTextRangeArray_get_Length(ranges, &n);
    for (int i = 0; i < n; i++) {
        IUIAutomationTextRange *range = NULL;
        BSTR words = NULL;
        size_t len;
        if (SUCCEEDED(IUIAutomationTextRangeArray_GetElement(ranges, i, &range)) && range && SUCCEEDED(IUIAutomationTextRange_GetText(range, MOST_SELECTED, &words)) && words && *words) {
            char *one = lines_of(words, &len);
            if (one && text->len) add_bytes(text, "\n", 1);
            if (one) add_bytes(text, one, len);
            free(one);
        }
        SysFreeString(words);
        LET_GO(range);
    }
    LET_GO(ranges);
    LET_GO(area);
    return true;
}

// Looks where the cursor is, and then around it: a button of a page has no text, and the page has.
static void look_at_cursor(IUIAutomation *ui, Selection *s, DWORD process) {
    IUIAutomationElement *at = NULL;
    IUIAutomationTreeWalker *way = NULL;
    BOOL hidden = FALSE;
    int whose = 0;
    if (SUCCEEDED(IUIAutomation_GetFocusedElement(ui, &at)) && at && (FAILED(IUIAutomationElement_get_CurrentProcessId(at, &whose)) || (DWORD)whose != process)) {
        LET_GO(at);
        at = NULL;
    }
    if (at && SUCCEEDED(IUIAutomationElement_get_CurrentIsPassword(at, &hidden)) && hidden) s->unsure = false;
    else if (at) IUIAutomation_get_ControlViewWalker(ui, &way);
    for (int i = 0; way && at && i < MOST_ABOVE; i++) {
        if (selected_in(at, &s->text)) {
            s->unsure = false;
            break;
        }
        IUIAutomationElement *above = NULL;
        IUIAutomationTreeWalker_GetParentElement(way, at, &above);
        LET_GO(at);
        at = above;
    }
    LET_GO(way);
    LET_GO(at);
}

// While the palette has the keyboard no app says where its cursor is. What is selected stays so, and is the only one in most windows.
static void look_around(IUIAutomation *ui, Selection *s) {
    IUIAutomationElement *window = NULL;
    IUIAutomationElementArray *all = NULL;
    IUIAutomationCondition *texts = NULL, *shown = NULL, *both = NULL;
    VARIANT yes = { .vt = VT_BOOL, .boolVal = VARIANT_TRUE }, no = { .vt = VT_BOOL, .boolVal = VARIANT_FALSE };
    int n = 0;
    IUIAutomation_CreatePropertyCondition(ui, UIA_IsTextPatternAvailablePropertyId, yes, &texts);
    IUIAutomation_CreatePropertyCondition(ui, UIA_IsPasswordPropertyId, no, &shown);
    if (texts && shown && SUCCEEDED(IUIAutomation_CreateAndCondition(ui, texts, shown, &both)) && SUCCEEDED(IUIAutomation_ElementFromHandle(ui, s->window, &window)) && window)
        IUIAutomationElement_FindAll(window, TreeScope_Subtree, both, &all);
    if (all) IUIAutomationElementArray_get_Length(all, &n);
    for (int i = 0; i < n && i < MOST_AREAS && !s->text.len; i++) {
        IUIAutomationElement *one = NULL;
        if (SUCCEEDED(IUIAutomationElementArray_GetElement(all, i, &one)) && one && selected_in(one, &s->text)) s->unsure = false;
        LET_GO(one);
    }
    LET_GO(all); LET_GO(window); LET_GO(both); LET_GO(shown); LET_GO(texts);
}

static bool is_class(HWND window, const wchar_t *const *names, size_t n) {
    wchar_t name[64] = L"";
    GetClassNameW(window, name, 64);
    for (size_t i = 0; i < n; i++) if (!wcscmp(name, names[i])) return true;
    return false;
}

// Browsers and what is made of them tell of a selection only once somebody asked before, and some editors in them never do.
static bool keeps_quiet(HWND window) {
    static const wchar_t *const names[] = { L"Chrome_WidgetWin_1", L"Chrome_WidgetWin_0", L"MozillaWindowClass" };
    return is_class(window, names, 3);
}

// Control and C ends what runs in a terminal.
static bool is_terminal(HWND window) {
    static const wchar_t *const names[] = { L"ConsoleWindowClass", L"CASCADIA_HOSTING_WINDOW_CLASS", L"PseudoConsoleWindow", L"mintty", L"PuTTY", L"KiTTY", L"VirtualConsoleClass", L"org.wezfurlong.wezterm", L"Window Class", L"Alacritty" };
    return is_class(window, names, sizeof names / sizeof *names);
}

static DWORD WINAPI read_selected(void *data) {
    Selection *s = data;
    bool com = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    IUIAutomation *ui = NULL;
    IUIAutomation2 *patient = NULL;
    DWORD process = 0, front = 0;
    GetWindowThreadProcessId(s->window, &process);
    GetWindowThreadProcessId(GetForegroundWindow(), &front);
    s->unsure = true;
    if (SUCCEEDED(CoCreateInstance(&CLSID_CUIAutomation8, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation2, (void **)&patient)) && patient) {
        IUIAutomation2_put_ConnectionTimeout(patient, PATIENCE);
        IUIAutomation2_put_TransactionTimeout(patient, PATIENCE);
        IUIAutomation2_QueryInterface(patient, &IID_IUIAutomation, (void **)&ui);
    }
    if (ui && front == process) look_at_cursor(ui, s, process);
    else if (ui) look_around(ui, s);
    if (!s->text.len && keeps_quiet(s->window)) s->unsure = true;
    LET_GO(ui);
    LET_GO(patient);
    if (com) CoUninitialize();
    told(s);
    return 0;
}

static Selection *ask_selection(HWND window, DWORD (WINAPI *work)(void *)) {
    Selection *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->users = 1;
    s->window = window;
    s->since = GetTickCount64();
    s->told = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!window) s->done = true;
    else if (IsHungAppWindow(window)) s->done = s->silent = true;
    else {
        s->users = 2;
        if (!begin_thread(work, s)) s->users = 1, s->done = s->silent = true;
    }
    return s;
}

// Starts asking the app that the palette was opened over for its selected text. That only looks, so an answer that comes when
// nobody waits for it any more goes nowhere.
void bloodcast_selected_ask(void) {
    done_with_selection(selection);
    selection = ask_selection(selection_of = target_window(), read_selected);
}

// Whether `bloodcast_selected_text` has something to say.
uint64_t bloodcast_selected_ready(void) { return !selection || selection->done || GetTickCount64() - selection->since > PATIENCE; }

void bloodcast_selected_drop(void) {
    done_with_selection(selection);
    selection = NULL;
}

// --- The clipboard, lent to an app

// Whether what is on it can be put back: what an app draws by itself cannot.
static size_t keep_parts(Part *parts, bool *all) {
    size_t n = 0, sum = 0, len;
    UINT made_of = 0;
    *all = true;
    for (UINT f = 0; (f = EnumClipboardFormats(f));) {
        // The system makes these of the text or the bitmap beside them.
        bool drawn = f == CF_BITMAP || f == CF_PALETTE || f == CF_METAFILEPICT || f == CF_ENHMETAFILE;
        if (drawn || (f >= CF_PRIVATEFIRST && f <= CF_GDIOBJLAST) || f == CF_OWNERDISPLAY || (f >= CF_DSPTEXT && f <= CF_DSPENHMETAFILE)) {
            made_of++;
            continue;
        }
        void *bytes = n < MOST_PARTS && sum < MOST_BYTES * 2 ? taken(f, MOST_BYTES * 2, &len) : NULL;
        // A mark may have no data.
        if (!bytes && n < MOST_PARTS && f >= 0xC000) bytes = calloc(1, 1), len = 1;
        if (!bytes) {
            *all = false;
            continue;
        }
        parts[n++] = (Part){ f, bytes, len };
        sum += len;
    }
    if (made_of && !n) *all = false;
    return n;
}

static void press_copy(void) {
    static const WORD held[] = { VK_LSHIFT, VK_RSHIFT, VK_LMENU, VK_RMENU, VK_LWIN, VK_RWIN, VK_LCONTROL, VK_RCONTROL };
    INPUT keys[12] = {};
    UINT n = 0;
    // The shortcut that began this may still be down.
    for (int i = 0; i < 8; i++) if (GetAsyncKeyState(held[i]) & 0x8000) keys[n++] = (INPUT){ .type = INPUT_KEYBOARD, .ki = { .wVk = held[i], .dwFlags = KEYEVENTF_KEYUP } };
    keys[n++] = (INPUT){ .type = INPUT_KEYBOARD, .ki = { .wVk = VK_CONTROL } };
    keys[n++] = (INPUT){ .type = INPUT_KEYBOARD, .ki = { .wVk = 'C' } };
    keys[n++] = (INPUT){ .type = INPUT_KEYBOARD, .ki = { .wVk = 'C', .dwFlags = KEYEVENTF_KEYUP } };
    keys[n++] = (INPUT){ .type = INPUT_KEYBOARD, .ki = { .wVk = VK_CONTROL, .dwFlags = KEYEVENTF_KEYUP } };
    SendInput(n, keys, sizeof *keys);
}

static DWORD last_input(void) {
    LASTINPUTINFO last = { .cbSize = sizeof last };
    GetLastInputInfo(&last);
    return last.dwTime;
}

static bool is_changed(DWORD from, DWORD ms) {
    for (ULONGLONG until = GetTickCount64() + ms; GetClipboardSequenceNumber() == from; Sleep(5)) if (GetTickCount64() >= until) return false;
    return true;
}

static void give_back(HWND window, const Part *parts, size_t n) {
    bool ok = put(window, parts, n, false);
    AcquireSRWLockExclusive(&lock);
    // It is the copy that it was.
    if (ok) seen = GetClipboardSequenceNumber();
    lent = 0;
    ReleaseSRWLockExclusive(&lock);
}

// Reads what the app just copied. An app empties the clipboard first, and then fills it.
static void take_selected(Selection *s) {
    for (ULONGLONG until = GetTickCount64() + TEXT_MAY_TAKE; !IsClipboardFormatAvailable(CF_UNICODETEXT) && !IsClipboardFormatAvailable(CF_HDROP) && GetTickCount64() < until; Sleep(5)) {}
    if (!open_within(NULL, TEXT_MAY_TAKE)) return;
    size_t len, size;
    // With nothing selected, VS Code and its kin copy the whole line, and say so.
    static const wchar_t line[] = L"\"isFromEmptySelection\":true";
    bool whole = false;
    uint8_t *about = taken(kind(KIND_CUSTOM), MOST_BYTES, &len);
    for (size_t i = 0; about && !whole && i + sizeof line - 2 <= len; i += 2) whole = !memcmp(about + i, line, sizeof line - 2);
    free(about);
    wchar_t *text = whole || IsClipboardFormatAvailable(CF_HDROP) ? NULL : taken(CF_UNICODETEXT, MOST_BYTES, &size);
    char *words = text ? lines_of(text, &len) : NULL;
    if (words) add_bytes(&s->text, words, len);
    free(words), free(text);
    CloseClipboard();
}

// Has the app copy what is selected, reads that, and puts back what was on the clipboard before.
static DWORD WINAPI copy_there(void *data) {
    Selection *s = data;
    HWND front = GetForegroundWindow();
    Part parts[MOST_PARTS];
    size_t n = 0;
    bool all = false, mine = front != s->window;
    HWND window = CreateWindowExW(0, L"STATIC", L"Bloodcast lends", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
    if (mine) SetForegroundWindow(s->window);
    for (int i = 0; i < 40 && GetForegroundWindow() != s->window; i++) Sleep(5);
    int64_t stamp = bloodcast_clipboard_stamp();
    if (window && GetForegroundWindow() == s->window && open_within(NULL, PATIENCE)) {
        n = keep_parts(parts, &all);
        // What was promised is there now, and has another number.
        AcquireSRWLockExclusive(&lock);
        if (all) seen = GetClipboardSequenceNumber(), lent = stamp ? stamp : 1;
        ReleaseSRWLockExclusive(&lock);
        CloseClipboard();
    }
    bool late = false;
    if (all) {
        DWORD from = GetClipboardSequenceNumber(), pressed;
        press_copy();
        Sleep(10);
        pressed = last_input();
        if (is_changed(from, COPY_MAY_TAKE)) {
            take_selected(s);
            give_back(window, parts, n);
        } else late = true;
        if (mine) SetForegroundWindow(front);
        atomic_fetch_add(&s->users, 1);
        told(s);
        // The app did not copy in time. When it does so later, that goes too, unless it may be the user's own copy by then.
        if (late && is_changed(from, LATE_COPY) && last_input() == pressed) {
            Sleep(TEXT_MAY_TAKE);
            give_back(window, parts, n);
        }
        AcquireSRWLockExclusive(&lock);
        lent = 0;
        ReleaseSRWLockExclusive(&lock);
        done_with_selection(s);
    } else {
        if (mine) SetForegroundWindow(front);
        told(s);
    }
    for (size_t i = 0; i < n; i++) free((void *)parts[i].bytes);
    if (window) DestroyWindow(window);
    return 0;
}

// Waits for an answer on the main thread, which other windows may need meanwhile.
static bool await_told(Selection *s, DWORD ms) {
    ULONGLONG until = GetTickCount64() + ms, now;
    while (!s->done && (now = GetTickCount64()) < until) {
        MSG m;
        if (MsgWaitForMultipleObjects(1, &s->told, FALSE, (DWORD)(until - now), QS_SENDMESSAGE) == WAIT_OBJECT_0 + 1) PeekMessageW(&m, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    }
    return s->done;
}

// Copies the text that `bloodcast_selected_ask` found, once. Returns its byte count, 0 when there is none, -2 when it is longer than
// `cap`, or -3 when the app does not answer. No permission is needed here, so it is never -1.
int64_t bloodcast_selected_text(uint8_t *out, size_t cap) {
    Selection *s = selection;
    selection = NULL;
    if (!s) return 0;
    bool silent = !s->done || s->silent;
    if (!silent && !s->text.len && s->unsure && s->window && !is_terminal(s->window)) {
        HWND window = s->window;
        done_with_selection(s);
        s = ask_selection(window, copy_there);
        silent = !s || !await_told(s, PATIENCE_COPY) || s->silent;
    }
    int64_t len = silent ? -3 : s->text.len > cap ? -2 : (int64_t)bc_give(s->text.data, s->text.len, out, cap);
    done_with_selection(s);
    return len;
}

// --- Files in Explorer

static void take_files(IShellBrowser *browser, Selection *s) {
    IShellView *view = NULL;
    IDataObject *chosen = NULL;
    FORMATETC drop = { .cfFormat = CF_HDROP, .dwAspect = DVASPECT_CONTENT, .lindex = -1, .tymed = TYMED_HGLOBAL };
    STGMEDIUM held;
    HWND shows = NULL;
    // Of several tabs only one is seen.
    if (SUCCEEDED(IShellBrowser_QueryActiveShellView(browser, &view)) && view && SUCCEEDED(IShellView_GetWindow(view, &shows)) && IsWindowVisible(shows) &&
        SUCCEEDED(IShellView_GetItemObject(view, SVGIO_SELECTION, &IID_IDataObject, (void **)&chosen)) && chosen && SUCCEEDED(IDataObject_GetData(chosen, &drop, &held))) {
        size_t len;
        char *all = files_in(held.hGlobal, 0, &len);
        if (all) add_bytes(&s->files, all, len);
        free(all);
        ReleaseStgMedium(&held);
    }
    LET_GO(chosen);
    LET_GO(view);
}

static bool is_desktop(HWND window) {
    static const wchar_t *const names[] = { L"Progman", L"WorkerW" };
    return is_class(window, names, 2);
}

static DWORD WINAPI read_files(void *data) {
    Selection *s = data;
    bool com = SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    IShellWindows *windows = NULL;
    long n = 0;
    if (FAILED(CoCreateInstance(&CLSID_ShellWindows, NULL, CLSCTX_ALL, &IID_IShellWindows, (void **)&windows))) windows = NULL;
    if (windows) IShellWindows_get_Count(windows, &n);
    for (long i = is_desktop(s->window) ? -1 : 0; windows && i < n && !s->files.len; i++) {
        VARIANT at = { .vt = VT_I4, .lVal = i }, none = { .vt = VT_EMPTY }, home = { .vt = VT_I4, .lVal = CSIDL_DESKTOP };
        IDispatch *one = NULL;
        IWebBrowserApp *about = NULL;
        IServiceProvider *has = NULL;
        IShellBrowser *browser = NULL;
        SHANDLE_PTR window = 0;
        long found = 0;
        if (i < 0) IShellWindows_FindWindowSW(windows, &home, &none, SWC_DESKTOP, &found, SWFO_NEEDDISPATCH, &one);
        else IShellWindows_Item(windows, at, &one);
        bool same = one && (i < 0 || (SUCCEEDED(IDispatch_QueryInterface(one, &IID_IWebBrowserApp, (void **)&about)) && SUCCEEDED(IWebBrowserApp_get_HWND(about, &window)) && (HWND)window == s->window));
        if (same && SUCCEEDED(IDispatch_QueryInterface(one, &IID_IServiceProvider, (void **)&has)) && SUCCEEDED(IServiceProvider_QueryService(has, &SID_STopLevelBrowser, &IID_IShellBrowser, (void **)&browser))) take_files(browser, s);
        LET_GO(browser); LET_GO(has); LET_GO(about); LET_GO(one);
        if (i < 0) break;
    }
    LET_GO(windows);
    if (com) CoUninitialize();
    told(s);
    return 0;
}

// After that there may be files, which Explorer tells. Writes their paths with a zero byte after each and returns the byte count, 0 when
// there are none, or less when it can't tell.
int64_t bloodcast_selected_files(uint8_t *out, size_t cap) {
    static const wchar_t *const names[] = { L"CabinetWClass", L"ExploreWClass" };
    HWND window = selection_of && IsWindow(selection_of) ? selection_of : NULL;
    if (!window || !(is_class(window, names, 2) || is_desktop(window))) return 0;
    Selection *s = ask_selection(window, read_files);
    bool silent = !s || !await_told(s, PATIENCE_COPY) || s->silent;
    int64_t len = silent ? -3 : s->files.len > cap ? -2 : (int64_t)bc_give(s->files.data, s->files.len, out, cap);
    done_with_selection(s);
    return len;
}
