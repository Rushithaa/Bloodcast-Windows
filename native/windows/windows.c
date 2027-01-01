// Windows of other programs, their apps, processes and menus. Places are in the pixels of the whole desktop, from the top left corner of the
// main display, without the unseen edge that Windows gives a window.
#include <winsock2.h>
#include <ws2tcpip.h>
#include "running.h"
#include <appmodel.h>
#include <dwmapi.h>
#include <iphlpapi.h>
#include <initguid.h>
#include <knownfolders.h>
#include <propkey.h>
#include <propsys.h>
#include <psapi.h>
#include <shellapi.h>
#include <shldisp.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdarg.h>
#include <stdio.h>
#include <tlhelp32.h>
#include <uiautomation.h>

int64_t bloodcast_target(void);
void bloodcast_tell(const uint8_t *text, size_t len);

#define MOST_WINDOWS 512
#define MOST_IDS 256
#define MOST_PATH 32768
// How long a window may take for one answer and for a change, in milliseconds.
#define PATIENCE 400
#define CHANGE 1000

static SRWLOCK g_lock = SRWLOCK_INIT;

// --- Text

typedef struct { char *data; size_t len, cap; } Text;

static void add(Text *t, const char *how, ...) {
    va_list args, again;
    va_start(args, how);
    va_copy(again, args);
    int n = vsnprintf(NULL, 0, how, args);
    va_end(args);
    if (n > 0 && t->len + (size_t)n + 1 > t->cap) {
        size_t cap = (t->len + (size_t)n + 1) * 2;
        char *data = realloc(t->data, cap);
        if (!data) abort();
        t->data = data;
        t->cap = cap;
    }
    if (n > 0) t->len += (size_t)vsnprintf(t->data + t->len, t->cap - t->len, how, again);
    va_end(again);
}

// `text` on one line, for the caller to free.
static char *line_of(const wchar_t *text) {
    char *out = bc_utf8(text, NULL);
    for (char *c = out; c && *c; c++) if ((unsigned char)*c < 32) *c = ' ';
    return out;
}

// --- Beside the main thread

enum { WAKE = WM_APP, TELL };

static LRESULT CALLBACK on_post(HWND window, UINT what, WPARAM w, LPARAM l) {
    if (what == TELL) {
        char *text = (char *)l;
        bloodcast_tell((const uint8_t *)text, strlen(text));
        free(text);
    }
    return what == WAKE || what == TELL ? 0 : DefWindowProcW(window, what, w, l);
}

// A window that nobody sees. What is posted to it wakes the main loop, and runs there.
static HWND g_post;

static void wake(void) { PostMessageW(g_post, WAKE, 0, 0); }

static void tell_later(char *text) { if (text && !PostMessageW(g_post, TELL, 0, (LPARAM)text)) free(text); }

// Runs something on a thread of its own. Only for the main thread.
static bool beside(LPTHREAD_START_ROUTINE run, void *data) {
    if (!g_post) {
        WNDCLASSW is = {.lpfnWndProc = on_post, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"BloodcastPost"};
        RegisterClassW(&is);
        g_post = CreateWindowExW(0, is.lpszClassName, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, is.hInstance, NULL);
    }
    HANDLE thread = CreateThread(NULL, 0, run, data, 0, NULL);
    if (thread) CloseHandle(thread);
    return thread != NULL;
}

static bool com_in(void) { return SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)); }
static void com_out(bool was) { if (was) CoUninitialize(); }

// --- Programs

static DWORD process_of(HWND window) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    return pid;
}

static bool is_class(HWND window, const wchar_t *name) {
    wchar_t is[64];
    return GetClassNameW(window, is, 64) && !wcscmp(is, name);
}

static BOOL CALLBACK other_process(HWND child, LPARAM data) {
    DWORD *pid = (DWORD *)data, own = process_of(child);
    if (!own || own == *pid) return TRUE;
    *pid = own;
    return FALSE;
}

// The process that a window is from. Windows itself draws the frame around an app of the Store.
static DWORD owner_of(HWND window) {
    DWORD pid = process_of(window);
    if (is_class(window, L"ApplicationFrameWindow")) EnumChildWindows(window, other_process, (LPARAM)&pid);
    return pid;
}

// The file that a process runs. For the caller to free, or NULL.
static wchar_t *file_of(DWORD pid) {
    HANDLE process = pid > 4 ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : NULL;
    if (!process) return NULL;
    DWORD n = MOST_PATH;
    wchar_t *out = calloc(n, sizeof *out);
    if (out && !QueryFullProcessImageNameW(process, 0, out, &n)) { free(out); out = NULL; }
    CloseHandle(process);
    return out;
}

static wchar_t *id_of_process(DWORD pid) {
    HANDLE process = pid > 4 ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : NULL;
    if (!process) return NULL;
    wchar_t id[APPLICATION_USER_MODEL_ID_MAX_LENGTH + 1];
    UINT32 n = APPLICATION_USER_MODEL_ID_MAX_LENGTH + 1;
    bool ok = GetApplicationUserModelId(process, &n, id) == ERROR_SUCCESS;
    CloseHandle(process);
    return ok ? _wcsdup(id) : NULL;
}

static wchar_t *text_in(IPropertyStore *store, REFPROPERTYKEY key) {
    PROPVARIANT value;
    PropVariantInit(&value);
    wchar_t *out = NULL;
    if (SUCCEEDED(IPropertyStore_GetValue(store, key, &value)) && value.vt == VT_LPWSTR && value.pwszVal[0]) out = _wcsdup(value.pwszVal);
    PropVariantClear(&value);
    return out;
}

// The name by which the taskbar knows the app of a window, or NULL.
static wchar_t *id_of(HWND window, DWORD pid) {
    IPropertyStore *store = NULL;
    wchar_t *out = NULL;
    if (SUCCEEDED(SHGetPropertyStoreForWindow(window, &IID_IPropertyStore, (void **)&store))) {
        out = text_in(store, &PKEY_AppUserModel_ID);
        IPropertyStore_Release(store);
    }
    return out ? out : id_of_process(pid);
}

// An app of the launcher: the program it starts, the name that the taskbar has for it, and its shortcut. Any may be NULL.
typedef struct { wchar_t *file, *id, *link; bool args; } App;

static void free_app(App *a) { free(a->file); free(a->id); free(a->link); *a = (App){}; }

static bool read_link(const wchar_t *path, App *a) {
    IShellLinkW *link = NULL;
    IPersistFile *file = NULL;
    IPropertyStore *store = NULL;
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link))) return false;
    bool ok = SUCCEEDED(IShellLinkW_QueryInterface(link, &IID_IPersistFile, (void **)&file)) && SUCCEEDED(IPersistFile_Load(file, path, STGM_READ));
    wchar_t to[MAX_PATH] = L"", args[8] = L"";
    if (ok && IShellLinkW_GetPath(link, to, MAX_PATH, NULL, 0) == S_OK && to[0]) a->file = _wcsdup(to);
    if (ok) a->args = FAILED(IShellLinkW_GetArguments(link, args, 8)) || args[0];
    if (ok && SUCCEEDED(IShellLinkW_QueryInterface(link, &IID_IPropertyStore, (void **)&store))) {
        a->id = text_in(store, &PKEY_AppUserModel_ID);
        IPropertyStore_Release(store);
    }
    if (ok) a->link = _wcsdup(path);
    if (file) IPersistFile_Release(file);
    IShellLinkW_Release(link);
    return a->file || a->id;
}

static const wchar_t STORE[] = L"shell:AppsFolder\\";
#define STORE_LEN (sizeof STORE / sizeof *STORE - 1)

// A fact about an app of the Store, or its name without `key`.
static wchar_t *fact_of_store(const wchar_t *path, REFPROPERTYKEY key) {
    IShellItem2 *item = NULL;
    wchar_t *text = NULL, *out = NULL;
    if (FAILED(SHCreateItemFromParsingName(path, NULL, &IID_IShellItem2, (void **)&item))) return NULL;
    if (SUCCEEDED(key ? IShellItem2_GetString(item, key, &text) : IShellItem2_GetDisplayName(item, SIGDN_NORMALDISPLAY, &text)) && text) out = _wcsdup(text);
    CoTaskMemFree(text);
    IShellItem2_Release(item);
    return out;
}

// What the path of an app leads to.
static App app_at(const uint8_t *bytes, size_t len) {
    App a = {};
    wchar_t *path = bc_wide_path(bytes, len);
    size_t n = path ? wcslen(path) : 0;
    if (n > STORE_LEN && !_wcsnicmp(path, STORE, STORE_LEN)) {
        a.id = _wcsdup(path + STORE_LEN);
        a.file = fact_of_store(path, &PKEY_Link_TargetParsingPath);
    } else if (n > 4 && !_wcsicmp(path + n - 4, L".lnk")) read_link(path, &a);
    else if (n) { a.file = path; path = NULL; }
    free(path);
    return a;
}

static bool is_process_of(const App *a, DWORD pid) {
    wchar_t *file = a->file ? file_of(pid) : NULL, *id = a->id && !a->file ? id_of_process(pid) : NULL;
    bool is = (file && !_wcsicmp(file, a->file)) || (id && !_wcsicmp(id, a->id));
    free(file);
    free(id);
    return is;
}

// Several apps can share one program, such as the sites that a browser shows as apps. They have names of their own.
static bool is_window_of(const App *a, HWND window) {
    DWORD pid = owner_of(window);
    wchar_t *id = a->id ? id_of(window, pid) : NULL;
    bool is = id && !_wcsicmp(id, a->id), other = id && !is && a->args;
    free(id);
    return is || (!other && is_process_of(a, pid));
}

// --- The Start menu

static App *g_start;
static size_t g_start_count;
static ULONGLONG g_start_read;
static SRWLOCK g_start_lock = SRWLOCK_INIT;

static void read_start(const wchar_t *folder, int deep) {
    WIN32_FIND_DATAW found;
    wchar_t path[2048];
    if (swprintf(path, 2048, L"%ls\\*", folder) < 0) return;
    HANDLE all = FindFirstFileW(path, &found);
    if (all == INVALID_HANDLE_VALUE) return;
    do {
        if (found.cFileName[0] == L'.' || swprintf(path, 2048, L"%ls\\%ls", folder, found.cFileName) < 0) continue;
        size_t n = wcslen(path);
        App a = {};
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (deep < 6) read_start(path, deep + 1); continue; }
        if (n < 5 || _wcsicmp(path + n - 4, L".lnk") || !read_link(path, &a)) { free_app(&a); continue; }
        App *more = realloc(g_start, (g_start_count + 1) * sizeof *more);
        if (!more) { free_app(&a); continue; }
        g_start = more;
        g_start[g_start_count++] = a;
    } while (FindNextFileW(all, &found));
    FindClose(all);
}

// An app may have been installed since the Start menu was read, but not every second.
static void have_start(void) {
    if (g_start_read && GetTickCount64() - g_start_read < 60000) return;
    for (size_t i = 0; i < g_start_count; i++) free_app(&g_start[i]);
    g_start_count = 0;
    for (int i = 0; i < 2; i++) {
        wchar_t *folder = NULL;
        if (SUCCEEDED(SHGetKnownFolderPath(i ? &FOLDERID_CommonPrograms : &FOLDERID_Programs, 0, NULL, &folder))) read_start(folder, 0);
        CoTaskMemFree(folder);
    }
    g_start_read = GetTickCount64();
}

static char *path_of_app(const wchar_t *file, const wchar_t *id) {
    if (id && wcschr(id, L'!')) {
        wchar_t path[512];
        return swprintf(path, 512, L"%ls%ls", STORE, id) > 0 ? bc_utf8_path(path, NULL) : NULL;
    }
    AcquireSRWLockExclusive(&g_start_lock);
    have_start();
    const App *best = NULL;
    int rank = 0;
    for (size_t i = 0; i < g_start_count; i++) {
        const App *a = &g_start[i];
        bool same = file && a->file && !_wcsicmp(a->file, file);
        // A shortcut that gives its program something to open is another thing, but better than none.
        int fit = id && a->id && !_wcsicmp(a->id, id) ? 3 : !same ? 0 : a->args ? 1 : 2;
        if (fit > rank) { rank = fit; best = a; }
    }
    char *out = best ? bc_utf8_path(best->link, NULL) : file ? bc_utf8_path(file, NULL) : NULL;
    ReleaseSRWLockExclusive(&g_start_lock);
    return out;
}

char *bc_app_of(HWND window) {
    bool in = com_in();
    DWORD pid = owner_of(window);
    wchar_t *file = file_of(pid), *id = id_of(window, pid);
    char *out = path_of_app(file, id);
    free(file);
    free(id);
    com_out(in);
    return out;
}

// What a program calls itself, or the name of its file.
static char *name_of(const wchar_t *file, const wchar_t *id) {
    if (id && wcschr(id, L'!')) {
        wchar_t path[512];
        wchar_t *name = swprintf(path, 512, L"%ls%ls", STORE, id) > 0 ? fact_of_store(path, NULL) : NULL;
        char *out = name ? line_of(name) : NULL;
        free(name);
        if (out) return out;
    }
    if (!file) return _strdup("");
    DWORD none, size = GetFileVersionInfoSizeW(file, &none);
    void *facts = size ? malloc(size) : NULL;
    struct { WORD language, page; } *lang = NULL;
    wchar_t *name = NULL, key[64];
    UINT n = 0;
    char *out = NULL;
    if (facts && GetFileVersionInfoW(file, 0, size, facts) && VerQueryValueW(facts, L"\\VarFileInfo\\Translation", (void **)&lang, &n) && n >= sizeof *lang) {
        swprintf(key, 64, L"\\StringFileInfo\\%04x%04x\\FileDescription", lang->language, lang->page);
        if (VerQueryValueW(facts, key, (void **)&name, &n) && n > 1 && name[0]) out = line_of(name);
    }
    free(facts);
    if (out && out[strspn(out, " ")]) return out;
    free(out);
    wchar_t *own = _wcsdup(PathFindFileNameW(file));
    PathRemoveExtensionW(own);
    out = line_of(own);
    free(own);
    return out;
}

// --- Windows

// Whether a window that Windows keeps out of sight is on another virtual desktop, and not an app of the Store that sleeps.
static bool is_elsewhere(HWND window) {
    IVirtualDesktopManager *all = NULL;
    BOOL here = TRUE;
    GUID on = {};
    bool in = com_in();
    if (SUCCEEDED(CoCreateInstance(&CLSID_VirtualDesktopManager, NULL, CLSCTX_INPROC_SERVER, &IID_IVirtualDesktopManager, (void **)&all))) {
        if (FAILED(IVirtualDesktopManager_IsWindowOnCurrentVirtualDesktop(all, window, &here)) || FAILED(IVirtualDesktopManager_GetWindowDesktopId(all, window, &on))) here = TRUE;
        IVirtualDesktopManager_Release(all);
    }
    com_out(in);
    return !here && memcmp(&on, &(GUID){}, sizeof on);
}

static bool is_desktop(HWND window) {
    static const wchar_t *const k[] = {L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"Windows.UI.Core.CoreWindow", L"XamlExplorerHostIslandWindow"};
    for (size_t i = 0; i < sizeof k / sizeof *k; i++) if (is_class(window, k[i])) return true;
    return false;
}

bool bc_is_app_window(HWND window, bool *away) {
    if (away) *away = false;
    if (!IsWindowVisible(window) || GetAncestor(window, GA_ROOT) != window || process_of(window) == GetCurrentProcessId() || is_desktop(window)) return false;
    LONG_PTR more = GetWindowLongPtrW(window, GWL_EXSTYLE);
    HWND owner = GetWindow(window, GW_OWNER);
    if (!(more & WS_EX_APPWINDOW) && (more & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE) || (owner && IsWindowVisible(owner)))) return false;
    if (!GetWindowTextLengthW(window)) return false;
    DWORD hidden = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &hidden, sizeof hidden)) && hidden) {
        if (!(hidden & DWM_CLOAKED_SHELL) || !is_elsewhere(window)) return false;
        if (away) *away = true;
    }
    return true;
}

typedef struct { HWND window; bool away; } Seen;
typedef struct { Seen all[MOST_WINDOWS]; size_t count; } Sight;

static BOOL CALLBACK see(HWND window, LPARAM data) {
    Sight *s = (Sight *)data;
    bool away;
    if (s->count < MOST_WINDOWS && bc_is_app_window(window, &away)) s->all[s->count++] = (Seen){window, away};
    return TRUE;
}

// The windows of other programs, the one used last first.
static Sight *look(void) {
    Sight *s = calloc(1, sizeof *s);
    if (!s) abort();
    EnumWindows(see, (LPARAM)s);
    return s;
}

// The window that `bloodcast_target` speaks of, by its handle or by its process, or else the one used last.
static HWND front_window(int64_t target) {
    HWND window = (HWND)(intptr_t)target;
    DWORD pid = 0;
    if (target > 0 && IsWindow(window)) {
        window = GetAncestor(window, GA_ROOT);
        if (IsWindowVisible(window) && !IsIconic(window) && process_of(window) != GetCurrentProcessId() && !is_desktop(window)) return window;
        pid = process_of(window);
    } else if (target > 0) pid = (DWORD)target;
    if (pid == GetCurrentProcessId()) pid = 0;
    Sight *s = look();
    HWND out = NULL;
    for (size_t i = 0; i < s->count && !out; i++) {
        HWND w = s->all[i].window;
        if (!s->all[i].away && !IsIconic(w) && (!pid || owner_of(w) == pid || process_of(w) == pid)) out = w;
    }
    free(s);
    return out;
}

static RECT frame_of(HWND window) {
    RECT r = {};
    if (IsIconic(window) || FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r))) GetWindowRect(window, &r);
    return r;
}

static bool has_style(HWND window, LONG_PTR style) { return (GetWindowLongPtrW(window, GWL_STYLE) & style) == style; }

static bool is_full(HWND window) {
    MONITORINFO on = {.cbSize = sizeof on};
    RECT r, both;
    GetWindowRect(window, &r);
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &on)) return false;
    UnionRect(&both, &r, &on.rcMonitor);
    return EqualRect(&both, &r) && !(IsZoomed(window) && has_style(window, WS_CAPTION));
}

// Waits until the window has done what it was told. Returns false when it does not answer.
static bool heard(HWND window) {
    DWORD_PTR out;
    return SendMessageTimeoutW(window, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, PATIENCE, &out) || GetLastError() != ERROR_TIMEOUT;
}

static bool becomes(HWND window, BOOL (WINAPI *is)(HWND), bool want) {
    for (int i = 0; i < CHANGE / 20; i++) {
        if ((is(window) != 0) == want) return true;
        Sleep(20);
    }
    return false;
}

static bool show(HWND window, int how, BOOL (WINAPI *is)(HWND), bool want) {
    ShowWindowAsync(window, how);
    return becomes(window, is, want);
}

static bool is_in_front(HWND window) {
    HWND now = GetForegroundWindow();
    return now && (now == window || GetAncestor(now, GA_ROOTOWNER) == GetAncestor(window, GA_ROOTOWNER));
}

// Windows lets a program do this while it is the one in front or had the last key. Otherwise it may still when it shares the keyboard with
// the one that is.
static bool to_front(HWND window) {
    if (IsIconic(window)) show(window, SW_RESTORE, IsIconic, false);
    HWND top = GetLastActivePopup(window);
    if (!top || !IsWindowVisible(top)) top = window;
    SetForegroundWindow(top);
    for (int i = 0; i < 5; i++) { if (is_in_front(window)) return true; Sleep(20); }
    DWORD own = GetCurrentThreadId(), its = GetWindowThreadProcessId(GetForegroundWindow(), NULL);
    MSG none;
    PeekMessageW(&none, NULL, WM_USER, WM_USER, PM_NOREMOVE);
    bool with = its && its != own && AttachThreadInput(own, its, TRUE);
    BringWindowToTop(top);
    SetForegroundWindow(top);
    if (with) AttachThreadInput(own, its, FALSE);
    for (int i = 0; i < 10; i++) { if (is_in_front(window)) return true; Sleep(20); }
    return false;
}

static void wait_hidden(HWND palette) { for (int i = 0; i < 25 && palette && IsWindowVisible(palette); i++) Sleep(20); }

// --- Commands for one window

// What windows.blood asks for.
enum { FRONT, MOVE, RAISE, MINIMIZE, FULL, BACK, MAXIMIZE };

typedef struct { uint64_t what, number; HWND window, palette; int64_t target; RECT to; } Errand;

// Every command has a number. An older one stops as soon as it sees a newer number.
static _Atomic uint64_t g_asked;
static char *g_told;
static HWND g_front;

static void tell(const Errand *e, Text *said) {
    AcquireSRWLockExclusive(&g_lock);
    bool newest = g_asked == e->number;
    if (newest) {
        free(g_told);
        g_told = said->data;
        if (e->what == FRONT) g_front = e->window;
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (newest) wake(); else free(said->data);
}

static BOOL CALLBACK add_room(HMONITOR at, HDC dc, LPRECT r, LPARAM data) {
    MONITORINFO is = {.cbSize = sizeof is};
    if (GetMonitorInfoW(at, &is)) add((Text *)data, "\n%ld\t%ld\t%ld\t%ld", is.rcWork.left, is.rcWork.top, is.rcWork.right - is.rcWork.left, is.rcWork.bottom - is.rcWork.top);
    return TRUE;
}

static void tell_front(Errand *e, Text *said) {
    HWND w = e->window = front_window(e->target);
    add(said, "done\n");
    if (w) {
        RECT r = frame_of(w);
        add(said, "%llu\t%ld\t%ld\t%ld\t%ld\t%d\t%d", (unsigned long long)(uintptr_t)w, r.left, r.top, r.right - r.left, r.bottom - r.top, !has_style(w, WS_THICKFRAME), is_full(w));
    }
    EnumDisplayMonitors(NULL, NULL, add_room, (LPARAM)said);
}

// Takes a window out of the state in which Windows itself has its place.
static void let_go(HWND window) {
    WINDOWPLACEMENT is = {.length = sizeof is};
    if (!IsZoomed(window) || !GetWindowPlacement(window, &is)) return;
    is.showCmd = SW_SHOWNOACTIVATE;
    is.flags = WPF_ASYNCWINDOWPLACEMENT;
    SetWindowPlacement(window, &is);
    becomes(window, IsZoomed, false);
}

// Returns why it stays, or NULL.
static const char *move_window(HWND w, RECT to, Text *said) {
    RECT before = frame_of(w), r = before;
    let_go(w);
    UINT how = SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS | (has_style(w, WS_THICKFRAME) ? 0 : SWP_NOSIZE);
    // On a display with another scale it changes its size and its edge once it is there.
    for (int pass = 0; pass < 3; pass++) {
        RECT outer, inner = frame_of(w);
        GetWindowRect(w, &outer);
        int x = to.left - (inner.left - outer.left), y = to.top - (inner.top - outer.top);
        int right = to.right + (outer.right - inner.right), bottom = to.bottom + (outer.bottom - inner.bottom);
        // One with more rights than Bloodcast does not let itself be moved.
        if (!SetWindowPos(w, NULL, x, y, right - x, bottom - y, how)) return "refused";
        if (!heard(w)) return "silent";
        for (int calm = 0, i = 0; calm < 3 && i < 40; i++) {
            RECT now = frame_of(w);
            calm = EqualRect(&now, &r) ? calm + 1 : 0;
            r = now;
            if (EqualRect(&now, &to)) break;
            Sleep(15);
        }
        if (EqualRect(&r, &to)) break;
    }
    if (EqualRect(&r, &before) && (r.left != to.left || r.top != to.top)) return "refused";
    add(said, "done\n%ld\t%ld\t%ld\t%ld", r.left, r.top, r.right - r.left, r.bottom - r.top);
    return NULL;
}

static void press(const WORD *keys, UINT n) {
    INPUT all[8] = {};
    for (UINT i = 0; i < n; i++) {
        all[i] = (INPUT){.type = INPUT_KEYBOARD, .ki = {.wVk = keys[i]}};
        all[2 * n - 1 - i] = (INPUT){.type = INPUT_KEYBOARD, .ki = {.wVk = keys[i], .dwFlags = KEYEVENTF_KEYUP}};
    }
    SendInput(2 * n, all, sizeof *all);
}

// Windows has no full screen that every window knows. Apps of the Store have a key for it, and so have the browsers, the Explorer and the
// Terminal. Elsewhere that key may do anything, so nobody else is sent it.
static bool toggle_full(HWND w) {
    static const wchar_t *const k[] = {L"Chrome_WidgetWin_1", L"MozillaWindowClass", L"CabinetWClass", L"CASCADIA_HOSTING_WINDOW_CLASS"};
    static const WORD store[] = {VK_LWIN, VK_SHIFT, VK_RETURN}, others[] = {VK_F11};
    bool is_store = is_class(w, L"ApplicationFrameWindow"), knows = is_store, was = is_full(w);
    for (size_t i = 0; i < sizeof k / sizeof *k; i++) knows |= is_class(w, k[i]);
    if (!knows || !to_front(w)) return false;
    press(is_store ? store : others, is_store ? 3 : 1);
    for (int i = 0; i < CHANGE / 20; i++) { Sleep(20); if (is_full(w) != was) return true; }
    return false;
}

static DWORD WINAPI run_errand(void *data) {
    Errand *e = data;
    HWND w = e->window;
    Text said = {};
    const char *why = NULL;
    bool ok = true;
    // Places are true pixels only for a thread that says it can take them.
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (e->what == FRONT) tell_front(e, &said);
    else if (!IsWindow(w) || g_asked != e->number) ok = false;
    else if (e->what != RAISE && !heard(w)) why = "silent";
    else if (e->what == MOVE) why = move_window(w, e->to, &said);
    else if (e->what == MINIMIZE) ok = show(w, SW_MINIMIZE, IsIconic, true);
    else if (e->what == MAXIMIZE) ok = has_style(w, WS_MAXIMIZEBOX) && show(w, SW_MAXIMIZE, IsZoomed, true);
    else if (e->what == BACK) ok = IsZoomed(w) && show(w, SW_RESTORE, IsZoomed, false);
    else if (e->what == FULL) ok = toggle_full(w);
    if (e->what == MAXIMIZE && ok) { heard(w); Sleep(30); }
    if (!said.data) add(&said, "%s", why ? why : ok ? "done" : "refused");
    bool raise = e->what == RAISE && ok;
    tell(e, &said);
    // The palette goes first, or Windows would bring the app from before to the front.
    if (raise) {
        wait_hidden(e->palette);
        if (g_asked == e->number) to_front(w);
    }
    free(e);
    return 0;
}

// Everything that Bloodcast does with windows. Windows needs no permission for it.
uint64_t bloodcast_window_powers(void) { return 1 | 2 | 8 | 16 | 32 | 64; }

// Starts something with a window, beside the main thread, and gives up what was asked for before.
void bloodcast_window_ask(uint64_t what, uint64_t id, int64_t x, int64_t y, int64_t w, int64_t h) {
    uint64_t number = ++g_asked;
    HWND window = what == FRONT ? NULL : (HWND)(uintptr_t)id;
    AcquireSRWLockExclusive(&g_lock);
    bool ok = what == FRONT || (what <= MAXIMIZE && window && (what == RAISE || window == g_front));
    free(g_told);
    g_told = ok ? NULL : _strdup("refused");
    ReleaseSRWLockExclusive(&g_lock);
    if (!ok) return;
    Errand *e = calloc(1, sizeof *e);
    if (!e) abort();
    *e = (Errand){what, number, window, bc_palette(), x, {(LONG)x, (LONG)y, (LONG)(x + w), (LONG)(y + h)}};
    if (beside(run_errand, e)) return;
    free(e);
    AcquireSRWLockExclusive(&g_lock);
    g_told = _strdup("refused");
    ReleaseSRWLockExclusive(&g_lock);
}

// Writes how that ended, once: a line with `done`, `refused` or `silent`. After the window in front there is a line for it and one for each
// display, and after a move one with the frame it has now.
uint64_t bloodcast_window_told(uint8_t *out, size_t cap) {
    AcquireSRWLockExclusive(&g_lock);
    uint64_t n = g_told ? bc_give(g_told, strlen(g_told), out, cap) : 0;
    if (n && n <= cap) { free(g_told); g_told = NULL; }
    ReleaseSRWLockExclusive(&g_lock);
    return n;
}

void bloodcast_window_drop(void) {
    g_asked++;
    AcquireSRWLockExclusive(&g_lock);
    free(g_told);
    g_told = NULL;
    ReleaseSRWLockExclusive(&g_lock);
}

// --- The list

static char *g_listed;
static _Atomic uint64_t g_list_asked;

typedef struct { uint64_t number; int64_t target; } Listing;

static DWORD WINAPI list_windows(void *data) {
    Listing *l = data;
    bool in = com_in();
    Sight *s = look();
    HWND front = front_window(l->target);
    Text all = {};
    add(&all, "\n");
    // The one the user came from goes after the others on screen, then those on other desktops, then the minimized ones.
    for (int place = 0; place < 4; place++) for (size_t i = 0; i < s->count; i++) {
        HWND w = s->all[i].window;
        bool tiny = IsIconic(w);
        if ((tiny ? 3 : s->all[i].away ? 2 : w == front ? 1 : 0) != place) continue;
        wchar_t title[512] = L"";
        GetWindowTextW(w, title, 512);
        DWORD pid = owner_of(w);
        wchar_t *file = file_of(pid), *id = id_of(w, pid);
        char *path = path_of_app(file, id), *name = name_of(file, id), *words = line_of(title);
        add(&all, "%llu\t%d\t%s\t%s\t%s\n", (unsigned long long)(uintptr_t)w, tiny, path ? path : "", name ? name : "", words ? words : "");
        free(path); free(name); free(words); free(file); free(id);
    }
    free(s);
    AcquireSRWLockExclusive(&g_lock);
    bool newest = g_list_asked == l->number;
    if (newest) { free(g_listed); g_listed = all.data; }
    ReleaseSRWLockExclusive(&g_lock);
    if (newest) wake(); else free(all.data);
    com_out(in);
    free(l);
    return 0;
}

void bloodcast_windows_forget(void) {
    g_list_asked++;
    AcquireSRWLockExclusive(&g_lock);
    free(g_listed);
    g_listed = NULL;
    ReleaseSRWLockExclusive(&g_lock);
}

// Starts making the list. `bloodcast_windows_found` has it when it is there.
void bloodcast_windows_ask(void) {
    bloodcast_windows_forget();
    Listing *l = malloc(sizeof *l);
    if (!l) abort();
    *l = (Listing){g_list_asked, bloodcast_target()};
    if (!beside(list_windows, l)) free(l);
}

// Writes the list, once. Without room it only returns how much it needs; 0 means that there is nothing new.
uint64_t bloodcast_windows_found(uint8_t *out, size_t cap) {
    AcquireSRWLockExclusive(&g_lock);
    uint64_t n = g_listed ? bc_give(g_listed, strlen(g_listed), out, cap) : 0;
    if (n && n <= cap) { free(g_listed); g_listed = NULL; }
    ReleaseSRWLockExclusive(&g_lock);
    return n;
}

// --- Apps

typedef struct { DWORD ids[MOST_IDS]; size_t count; } Ids;

static bool is_explorer(DWORD pid) {
    wchar_t *file = file_of(pid), own[MAX_PATH + 16] = L"";
    wcscpy(own + GetWindowsDirectoryW(own, MAX_PATH), L"\explorer.exe");
    bool is = file && !_wcsicmp(file, own);
    free(file);
    return is;
}

// The processes of an app. The Explorer is left out: it is the taskbar and the desktop too.
static void find_processes(const App *a, Ids *ids) {
    HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W p = {.dwSize = sizeof p};
    DWORD session = 0, its;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    if (all == INVALID_HANDLE_VALUE) return;
    for (BOOL on = Process32FirstW(all, &p); on; on = Process32NextW(all, &p)) {
        DWORD pid = p.th32ProcessID;
        if (pid <= 4 || pid == GetCurrentProcessId() || !ProcessIdToSessionId(pid, &its) || its != session) continue;
        if (ids->count < MOST_IDS && is_process_of(a, pid) && !is_explorer(pid)) ids->ids[ids->count++] = pid;
    }
    CloseHandle(all);
}

enum { COUNT, HIDE, CLOSE, ASKING };

// Does `what` with each window of an app, or of the process `pid` without one. Returns with how many that worked.
static uint64_t each_window(const App *a, DWORD pid, int what) {
    Sight *s = look();
    uint64_t n = 0;
    for (size_t i = 0; i < s->count; i++) {
        HWND w = s->all[i].window;
        if (a ? !is_window_of(a, w) : owner_of(w) != pid) continue;
        if (what == HIDE && (IsIconic(w) || !ShowWindowAsync(w, SW_MINIMIZE))) continue;
        if (what == CLOSE && !PostMessageW(w, WM_CLOSE, 0, 0)) continue;
        n++;
        if (what == ASKING) { to_front(w); break; }
    }
    free(s);
    return n;
}

typedef struct { App app; DWORD pid; } Closed;

// Who still has a window asks something, and that has to be seen.
static DWORD WINAPI bring_question(void *data) {
    Closed *c = data;
    bool in = com_in();
    Sleep(600);
    each_window(c->app.file || c->app.id ? &c->app : NULL, c->pid, ASKING);
    free_app(&c->app);
    free(c);
    com_out(in);
    return 0;
}

static uint64_t close_windows(const App *a, DWORD pid) {
    uint64_t n = each_window(a, pid, CLOSE);
    Closed *c = n ? calloc(1, sizeof *c) : NULL;
    if (!c) return n;
    if (a) c->app = (App){a->file ? _wcsdup(a->file) : NULL, a->id ? _wcsdup(a->id) : NULL, NULL, a->args};
    c->pid = pid;
    if (!beside(bring_question, c)) { free_app(&c->app); free(c); }
    return n;
}

// Takes the windows of the running app at `path` off the screen. Returns how many were on it.
uint64_t bloodcast_hide_app(const uint8_t *path, size_t len) {
    bool in = com_in();
    App a = app_at(path, len);
    uint64_t n = each_window(&a, 0, HIDE);
    free_app(&a);
    com_out(in);
    return n;
}

// Nobody can ask it to quit. It can only be ended, which loses what is not saved. `MUST_END` in actions.blood.
#define MUST_END (1ull << 32)

static uint64_t quit(const App *a) {
    uint64_t n = close_windows(a, 0);
    if (n) return n;
    Ids ids = {};
    find_processes(a, &ids);
    return ids.count ? MUST_END : 0;
}

static uint64_t end_all(const Ids *ids) {
    uint64_t n = 0;
    for (size_t i = 0; i < ids->count; i++) {
        HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, ids->ids[i]);
        if (process && TerminateProcess(process, 1)) n++;
        if (process) CloseHandle(process);
    }
    return n;
}

// Asks the running app at `path` to quit; it can still ask what to do with unsaved work. Returns how many windows were asked, or `MUST_END`.
uint64_t bloodcast_quit_app(const uint8_t *path, size_t len) {
    bool in = com_in();
    App a = app_at(path, len);
    uint64_t n = quit(&a);
    free_app(&a);
    com_out(in);
    return n;
}

typedef struct { App app; wchar_t *path; Ids ids; bool unseen; } Again;

static void free_again(Again *a) { free_app(&a->app); free(a->path); free(a); }

static bool lives(const Again *a) {
    for (size_t i = 0; i < a->ids.count; i++) {
        HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, a->ids.ids[i]);
        bool on = process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
        if (process) CloseHandle(process);
        if (on) return true;
    }
    return false;
}

static DWORD WINAPI open_once_over(void *data) {
    Again *a = data;
    bool in = com_in(), over = false;
    ULONGLONG until = GetTickCount64() + 60000, closed = 0;
    while (!over && GetTickCount64() < until) {
        Sleep(250);
        bool on = lives(a), open = a->unseen ? on : each_window(&a->app, 0, COUNT) > 0;
        if (open) closed = 0; else if (!closed) closed = GetTickCount64();
        // Opened while it is still ending, many an app only finds itself. One that lives on without windows shows them again.
        over = !open && (!on || GetTickCount64() - closed > 3000);
    }
    if (over) {
        SHELLEXECUTEINFOW how = {.cbSize = sizeof how, .fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI, .lpFile = a->path, .nShow = SW_SHOWNORMAL};
        ShellExecuteExW(&how);
    }
    free_again(a);
    com_out(in);
    return 0;
}

// Quits or ends the running app at `path` and opens it again. When it asks about unsaved work and gets no answer for a minute, it just stays.
static uint64_t start_again(const uint8_t *path, size_t len, bool end) {
    bool in = com_in();
    Again *a = calloc(1, sizeof *a);
    if (!a) abort();
    a->app = app_at(path, len);
    a->path = bc_wide_path(path, len);
    a->unseen = !each_window(&a->app, 0, COUNT);
    find_processes(&a->app, &a->ids);
    uint64_t n = end ? end_all(&a->ids) : quit(&a->app);
    if (!n || n == MUST_END || !beside(open_once_over, a)) free_again(a);
    com_out(in);
    return n;
}

uint64_t bloodcast_restart_app(const uint8_t *path, size_t len) { return start_again(path, len, false); }

// Ends the app at `path`, which `MUST_END` was said of, and opens it again with `anew`. Returns how many processes it had.
uint64_t bloodcast_end_app(uint64_t anew, const uint8_t *path, size_t len) {
    if (anew) return start_again(path, len, true);
    bool in = com_in();
    App a = app_at(path, len);
    Ids ids = {};
    find_processes(&a, &ids);
    free_app(&a);
    com_out(in);
    return end_all(&ids);
}

static uint64_t show_desktop(void) {
    IShellDispatch4 *shell = NULL;
    bool in = com_in(), ok = false;
    if (SUCCEEDED(CoCreateInstance(&CLSID_Shell, NULL, CLSCTX_INPROC_SERVER, &IID_IShellDispatch4, (void **)&shell))) {
        ok = SUCCEEDED(IShellDispatch4_ToggleDesktop(shell));
        IShellDispatch4_Release(shell);
    }
    com_out(in);
    return ok;
}

// Minimizes the other windows (0), shows the minimized ones (1), or closes those of the other apps (2) or of all (3), which can still ask what
// to do with unsaved work. "Other" leaves out the app in front. Returns how many there were. Shows the desktop, or the windows again, with 4.
uint64_t bloodcast_all_apps(uint64_t what) {
    if (what == 4) return show_desktop();
    if (what > 4) return 0;
    HWND front = front_window(bloodcast_target());
    DWORD own = front && what != 3 ? owner_of(front) : 0;
    Sight *s = look();
    uint64_t n = 0;
    for (size_t i = 0; i < s->count; i++) {
        HWND w = s->all[i].window;
        if (what != 1 && own && owner_of(w) == own) continue;
        if (what < 2 && (IsIconic(w) != 0) != (what == 1)) continue;
        WINDOWPLACEMENT is = {.length = sizeof is};
        GetWindowPlacement(w, &is);
        int how = what == 0 ? SW_SHOWMINNOACTIVE : is.flags & WPF_RESTORETOMAXIMIZED ? SW_RESTORE : SW_SHOWNOACTIVATE;
        n += what < 2 ? ShowWindowAsync(w, how) != 0 : PostMessageW(w, WM_CLOSE, 0, 0) != 0;
    }
    free(s);
    return n;
}

// --- Processes

typedef struct { DWORD pid, port; } Door;
typedef struct { Door *all; size_t count; } Doors;

static void find_doors(Doors *d, ULONG family) {
    DWORD size = 0, said;
    void *table = NULL;
    // Some more may come in between.
    while ((said = GetExtendedTcpTable(table, &size, FALSE, family, TCP_TABLE_OWNER_PID_LISTENER, 0)) == ERROR_INSUFFICIENT_BUFFER) {
        free(table);
        table = malloc(size += 1024);
        if (!table) return;
    }
    DWORD n = said == NO_ERROR && table ? *(DWORD *)table : 0;
    Door *more = n ? realloc(d->all, (d->count + n) * sizeof *more) : NULL;
    if (more) d->all = more;
    for (DWORD i = 0; more && i < n; i++) {
        DWORD port, pid;
        if (family == AF_INET) { port = ((MIB_TCPTABLE_OWNER_PID *)table)->table[i].dwLocalPort; pid = ((MIB_TCPTABLE_OWNER_PID *)table)->table[i].dwOwningPid; }
        else { port = ((MIB_TCP6TABLE_OWNER_PID *)table)->table[i].dwLocalPort; pid = ((MIB_TCP6TABLE_OWNER_PID *)table)->table[i].dwOwningPid; }
        d->all[d->count++] = (Door){pid, (port & 255) << 8 | (port >> 8 & 255)};
    }
    free(table);
}

static TOKEN_USER *user_of(HANDLE process) {
    HANDLE token = NULL;
    DWORD size = 0;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return NULL;
    GetTokenInformation(token, TokenUser, NULL, 0, &size);
    TOKEN_USER *out = size ? malloc(size) : NULL;
    if (out && !GetTokenInformation(token, TokenUser, out, size, &size)) { free(out); out = NULL; }
    CloseHandle(token);
    return out;
}

typedef struct { uint64_t began, used; } Times;

static uint64_t ticks(FILETIME t) { return (uint64_t)t.dwHighDateTime << 32 | t.dwLowDateTime; }

static Times times_of(HANDLE process) {
    FILETIME began = {}, ended, system = {}, user = {};
    GetProcessTimes(process, &began, &ended, &system, &user);
    return (Times){ticks(began), (ticks(system) + ticks(user)) * 100};
}

// Memory that it does not share, as the Task Manager counts it where Windows tells that.
static uint64_t memory_of(HANDLE process) {
    // PROCESS_MEMORY_COUNTERS_EX2, from Windows 10 22H2 on.
    struct { PROCESS_MEMORY_COUNTERS_EX is; SIZE_T own; ULONG64 shared; } new = {.is.cb = sizeof new};
    PROCESS_MEMORY_COUNTERS_EX old = {.cb = sizeof old};
    if (GetProcessMemoryInfo(process, (PROCESS_MEMORY_COUNTERS *)&new, sizeof new) && new.own) return new.own;
    return GetProcessMemoryInfo(process, (PROCESS_MEMORY_COUNTERS *)&old, sizeof old) ? old.PrivateUsage : 0;
}

static void add_process(Text *told, DWORD pid, DWORD parent, const TOKEN_USER *me, const wchar_t *own, const Doors *doors) {
    HANDLE process = pid > 4 && pid != GetCurrentProcessId() ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : NULL;
    if (!process) return;
    TOKEN_USER *user = user_of(process);
    wchar_t *file = user && EqualSid(user->User.Sid, me->User.Sid) ? file_of(pid) : NULL;
    if (file && (!own || _wcsicmp(file, own))) {
        Times t = times_of(process);
        // Numbers are used again: who began later is no parent.
        HANDLE from = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, parent);
        if (from && times_of(from).began > t.began) parent = 0;
        if (from) CloseHandle(from);
        char *path = bc_utf8_path(file, NULL);
        add(told, "%lu\t%lu\t%llu\t%llu\t%s", pid, parent, (unsigned long long)t.used, (unsigned long long)memory_of(process), path ? path : "");
        const char *before = "\t";
        for (size_t i = 0; i < doors->count; i++) if (doors->all[i].pid == pid) { add(told, "%s%lu", before, doors->all[i].port); before = ","; }
        add(told, "\n");
        free(path);
    }
    free(file);
    free(user);
    CloseHandle(process);
}

// Writes the user's own processes, one per line: its number, its parent's, nanoseconds on a processor, bytes of memory that it does not share,
// the file it runs, and the ports where it waits for others, if any. Bloodcast itself is left out, with what helps it.
uint64_t bloodcast_processes(uint8_t *out, size_t cap) {
    HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W p = {.dwSize = sizeof p};
    if (all == INVALID_HANDLE_VALUE) return 0;
    Text told = {};
    Doors doors = {};
    find_doors(&doors, AF_INET);
    find_doors(&doors, AF_INET6);
    TOKEN_USER *me = user_of(GetCurrentProcess());
    wchar_t *own = file_of(GetCurrentProcessId());
    for (BOOL on = me && Process32FirstW(all, &p); on; on = Process32NextW(all, &p)) add_process(&told, p.th32ProcessID, p.th32ParentProcessID, me, own, &doors);
    CloseHandle(all);
    free(doors.all);
    free(me);
    free(own);
    // What does not fit is left out, by whole lines.
    size_t n = told.len;
    if (n > cap) for (n = cap; n && told.data[n - 1] != '\n'; n--) {}
    uint64_t given = n ? bc_give(told.data, n, out, cap) : 0;
    free(told.data);
    return given;
}

// Ends a process if it still runs the file it was listed with. Returns 1, or 0 when it is gone already, or 2 when that is not allowed, or 3 when
// its windows were asked to close. One without a window has nobody to ask, so it ends at once even without `force`.
uint64_t bloodcast_stop_process(int64_t pid, uint64_t force, const uint8_t *path, size_t len) {
    wchar_t *now = pid > 4 && pid <= UINT32_MAX ? file_of((DWORD)pid) : NULL, *was = bc_wide_path(path, len);
    bool same = now && was && !_wcsicmp(now, was);
    free(now);
    free(was);
    if (!same || (DWORD)pid == GetCurrentProcessId()) return 0;
    if (!force && close_windows(NULL, (DWORD)pid)) return 3;
    HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, (DWORD)pid);
    if (!process) return GetLastError() == ERROR_INVALID_PARAMETER ? 0 : 2;
    bool ok = TerminateProcess(process, 1);
    CloseHandle(process);
    return ok ? 1 : 2;
}

// --- The menus of the app in front. Most programs leave them to Windows, where they can be read without opening them. Others draw them
// themselves and tell of them through UI Automation, where what is in a menu is often only there while it is open.

#define MOST_ITEMS 6000
#define DEEPEST 8
// Milliseconds: for all of it, for one answer, and until the palette says that it takes a while.
#define LONGEST 8000
#define ONE_ANSWER 2000
#define SLOW 400

// An item is a place in a menu of Windows, or an element of UI Automation.
typedef struct { HMENU menu; UINT id; int at, above; wchar_t *title; IUIAutomationElement *element; } Item;
typedef struct { uint64_t number; HWND window; ULONGLONG until; size_t count; Text said; bool silent; } Reading;

static _Atomic uint64_t g_menus_asked;
static Item *g_items;
static size_t g_item_count;
static HWND g_menus_of;
static Text g_menus_told;
// When the reading began, or 0 once something was said of it.
static ULONGLONG g_menus_since;

static void free_item(Item *i) { free(i->title); if (i->element) IUIAutomationElement_Release(i->element); }

static bool goes_on(const Reading *r) { return g_menus_asked == r->number && r->count < MOST_ITEMS && GetTickCount64() < r->until; }

static void say_menus(Reading *r, const char *state) {
    AcquireSRWLockExclusive(&g_lock);
    bool newest = g_menus_asked == r->number;
    if (newest) {
        add(&g_menus_told, "%s\n%s", state, r->said.data ? r->said.data : "");
        g_menus_since = 0;
    }
    ReleaseSRWLockExclusive(&g_lock);
    free(r->said.data);
    r->said = (Text){};
    if (newest) wake();
}

typedef struct { unsigned ch, mods; } Keys;

static bool is_word(const wchar_t *text, size_t n, const wchar_t *word) { return wcslen(word) == n && !_wcsnicmp(text, word, n); }

// A shortcut as menus.blood takes it: what macOS has for a key without a letter, and Shift 1, Alt 2, Win 4, no Ctrl 8.
static Keys keys_in(const wchar_t *text) {
    static const struct { const wchar_t *name; unsigned ch; } k[] = {
        {L"Space", 32}, {L"Tab", 9}, {L"Enter", 13}, {L"Return", 13}, {L"Esc", 27}, {L"Escape", 27}, {L"Plus", L'+'}, {L"Minus", L'-'}, {L"Backspace", 8}, {L"Bksp", 8}, {L"Del", 0x7F}, {L"Delete", 0x7F},
        {L"Up", 0xF700}, {L"Down", 0xF701}, {L"Left", 0xF702}, {L"Right", 0xF703}, {L"Up Arrow", 0xF700}, {L"Down Arrow", 0xF701}, {L"Left Arrow", 0xF702}, {L"Right Arrow", 0xF703},
        {L"Home", 0xF729}, {L"End", 0xF72B}, {L"PgUp", 0xF72C}, {L"Page Up", 0xF72C}, {L"PgDn", 0xF72D}, {L"PgDown", 0xF72D}, {L"Page Down", 0xF72D},
    };
    Keys out = {0, 8};
    while (*text) {
        while (*text == L' ') text++;
        // The plus can be the key itself.
        size_t n = *text ? 1 + wcscspn(text + 1, L"+") : 0, whole = n;
        while (n && text[n - 1] == L' ') n--;
        if (!text[whole]) {
            if (n == 1) out.ch = towupper(text[0]);
            else if (n < 4 && (text[0] == L'F' || text[0] == L'f') && iswdigit(text[1])) { int f = _wtoi(text + 1); if (f > 0 && f < 25) out.ch = 0xF703 + (unsigned)f; }
            else for (size_t i = 0; i < sizeof k / sizeof *k; i++) if (is_word(text, n, k[i].name)) out.ch = k[i].ch;
            return out.ch ? out : (Keys){};
        }
        if (is_word(text, n, L"Ctrl") || is_word(text, n, L"Control") || is_word(text, n, L"Strg")) out.mods &= ~8u;
        else if (is_word(text, n, L"Shift") || is_word(text, n, L"Umschalt") || is_word(text, n, L"Maj")) out.mods |= 1;
        else if (is_word(text, n, L"Alt")) out.mods |= 2;
        else if (is_word(text, n, L"Win") || is_word(text, n, L"Windows")) out.mods |= 4;
        else return (Keys){};
        text += whole + 1;
    }
    return (Keys){};
}

static void add_item(Reading *r, Item item, const wchar_t *path, const wchar_t *keys, bool on) {
    AcquireSRWLockExclusive(&g_lock);
    bool newest = g_menus_asked == r->number;
    Item *more = newest ? realloc(g_items, (g_item_count + 1) * sizeof *more) : NULL;
    if (more) { g_items = more; g_items[g_item_count++] = item; }
    ReleaseSRWLockExclusive(&g_lock);
    if (!more) { free_item(&item); return; }
    Keys k = keys_in(keys);
    char *where = line_of(path), *title = line_of(item.title);
    add(&r->said, "%llu\t%s\t%s\t%u\t0\t0\t%u\t%d\n", (unsigned long long)(r->number * MOST_ITEMS + r->count++), where ? where : "", title ? title : "", k.ch, k.mods, on);
    free(where);
    free(title);
}

static wchar_t *inside(const wchar_t *path, const wchar_t *title) {
    size_t n = wcslen(path) + wcslen(title) + 4;
    wchar_t *out = calloc(n, sizeof *out);
    if (!out) abort();
    wcscat(wcscat(wcscpy(out, path), *path ? L" \u203a " : L""), title);
    return out;
}

// What an item is called, for the caller to free, without the signs for its letter. `keys` gets what is written at the right.
static wchar_t *title_of(HMENU menu, int at, wchar_t *keys, size_t cap) {
    wchar_t text[512] = L"", *to = text;
    *keys = 0;
    MENUITEMINFOW is = {.cbSize = sizeof is, .fMask = MIIM_STRING, .dwTypeData = text, .cch = 511};
    if (!GetMenuItemInfoW(menu, (UINT)at, TRUE, &is)) return NULL;
    wchar_t *tab = wcschr(text, L'\t');
    if (tab) { *tab = 0; wcsncpy(keys, tab + 1, cap - 1); keys[cap - 1] = 0; }
    for (const wchar_t *from = text; *from; from++) {
        if (*from == L'&' && from[1]) from++;
        *to++ = *from;
    }
    *to = 0;
    while (to > text && to[-1] == L' ') *--to = 0;
    return *text ? _wcsdup(text) : NULL;
}

// Programs set the ticks and the grey of a menu when it is about to open.
static bool prepare(HWND w, HMENU menu, int at) {
    DWORD_PTR none;
    return SendMessageTimeoutW(w, WM_INITMENUPOPUP, (WPARAM)menu, MAKELPARAM(at, FALSE), SMTO_ABORTIFHUNG, ONE_ANSWER, &none) || GetLastError() != ERROR_TIMEOUT;
}
static void settle(HWND w, HMENU menu) { PostMessageW(w, WM_UNINITMENUPOPUP, (WPARAM)menu, 0); }

static void read_menu(Reading *r, HMENU menu, int above, const wchar_t *path, int deep) {
    if (deep && !prepare(r->window, menu, above)) { r->silent = true; return; }
    int n = GetMenuItemCount(menu);
    for (int i = 0; i < n && !r->silent && goes_on(r); i++) {
        wchar_t keys[64];
        MENUITEMINFOW is = {.cbSize = sizeof is, .fMask = MIIM_FTYPE | MIIM_ID | MIIM_STATE | MIIM_SUBMENU};
        wchar_t *title = GetMenuItemInfoW(menu, (UINT)i, TRUE, &is) && !(is.fType & MFT_SEPARATOR) ? title_of(menu, i, keys, 64) : NULL;
        if (!title) continue;
        if (is.hSubMenu) {
            wchar_t *in = inside(path, title);
            if (deep < DEEPEST) read_menu(r, is.hSubMenu, i, in, deep + 1);
            free(in);
            free(title);
            if (!deep && !r->silent && goes_on(r)) say_menus(r, "more");
        } else add_item(r, (Item){menu, is.wID, i, above, title, NULL}, *path ? path : title, keys, is.fState & MFS_CHECKED);
    }
    if (deep) settle(r->window, menu);
}

static IUnknown *pattern_of(IUIAutomationElement *e, PATTERNID which, const IID *as) {
    IUnknown *out = NULL;
    return SUCCEEDED(IUIAutomationElement_GetCurrentPatternAs(e, which, as, (void **)&out)) ? out : NULL;
}

static void read_elements(Reading *r, IUIAutomationElement *parent, IUIAutomationCondition *every, const wchar_t *path, int deep) {
    IUIAutomationElementArray *all = NULL;
    int n = 0;
    if (FAILED(IUIAutomationElement_FindAll(parent, TreeScope_Children, every, &all)) || !all) return;
    IUIAutomationElementArray_get_Length(all, &n);
    for (int i = 0; i < n && goes_on(r); i++) {
        IUIAutomationElement *e = NULL;
        CONTROLTYPEID type = 0;
        if (FAILED(IUIAutomationElementArray_GetElement(all, i, &e)) || !e) continue;
        IUIAutomationElement_get_CurrentControlType(e, &type);
        if (type == UIA_MenuItemControlTypeId) {
            BSTR title = NULL, keys = NULL;
            enum ToggleState on = ToggleState_Off;
            IUIAutomationElement_get_CurrentName(e, &title);
            IUIAutomationElement_get_CurrentAcceleratorKey(e, &keys);
            IUIAutomationTogglePattern *toggle = (void *)pattern_of(e, UIA_TogglePatternId, &IID_IUIAutomationTogglePattern);
            if (toggle) { IUIAutomationTogglePattern_get_CurrentToggleState(toggle, &on); IUIAutomationTogglePattern_Release(toggle); }
            if (title && *title) {
                size_t before = r->count;
                wchar_t *in = deep ? inside(path, title) : _wcsdup(title);
                if (deep < DEEPEST) read_elements(r, e, every, in, deep + 1);
                free(in);
                if (r->count == before) {
                    IUIAutomationElement_AddRef(e);
                    add_item(r, (Item){.title = _wcsdup(title), .element = e}, path, keys ? keys : L"", on == ToggleState_On);
                }
            }
            SysFreeString(title);
            SysFreeString(keys);
        } else if (deep < DEEPEST) read_elements(r, e, every, path, deep + 1);
        IUIAutomationElement_Release(e);
    }
    IUIAutomationElementArray_Release(all);
}

// Reads the menu bar that the program draws itself. The one of Windows, with Move and Close, is no menu of the program.
static void read_drawn(Reading *r) {
    IUIAutomation2 *ui = NULL;
    if (FAILED(CoCreateInstance(&CLSID_CUIAutomation8, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation2, (void **)&ui))) return;
    IUIAutomation2_put_ConnectionTimeout(ui, ONE_ANSWER);
    IUIAutomation2_put_TransactionTimeout(ui, ONE_ANSWER);
    IUIAutomationElement *top = NULL, *bar = NULL;
    IUIAutomationCondition *is = NULL, *system = NULL, *other = NULL, *both = NULL, *every = NULL;
    VARIANT type = {.vt = VT_I4, .lVal = UIA_MenuBarControlTypeId}, name = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"SystemMenuBar")};
    HRESULT how = IUIAutomation2_ElementFromHandle(ui, r->window, &top);
    if (SUCCEEDED(how) && SUCCEEDED(IUIAutomation2_CreatePropertyCondition(ui, UIA_ControlTypePropertyId, type, &is))
        && SUCCEEDED(IUIAutomation2_CreatePropertyCondition(ui, UIA_AutomationIdPropertyId, name, &system)) && SUCCEEDED(IUIAutomation2_CreateNotCondition(ui, system, &other))
        && SUCCEEDED(IUIAutomation2_CreateAndCondition(ui, is, other, &both)) && SUCCEEDED(IUIAutomation2_CreateTrueCondition(ui, &every))) {
        how = IUIAutomationElement_FindFirst(top, TreeScope_Descendants, both, &bar);
        if (bar) {
            // What is in the bar itself is listed below the name of the app.
            wchar_t *file = file_of(owner_of(r->window)), *app = NULL;
            char *called = name_of(file, NULL);
            app = bc_wide(called, called ? strlen(called) : 0);
            read_elements(r, bar, every, app ? app : L"", 0);
            free(app);
            free(called);
            free(file);
        }
    }
    r->silent = how == (HRESULT)UIA_E_TIMEOUT;
    VariantClear(&name);
    IUnknown *const held[] = {(IUnknown *)bar, (IUnknown *)top, (IUnknown *)both, (IUnknown *)other, (IUnknown *)system, (IUnknown *)is, (IUnknown *)every, (IUnknown *)ui};
    for (size_t i = 0; i < sizeof held / sizeof *held; i++) if (held[i]) IUnknown_Release(held[i]);
}

static HMENU menu_of(HWND *window) {
    HMENU menu = GetMenu(*window);
    HWND over = menu ? NULL : GetAncestor(*window, GA_ROOTOWNER);
    if (over && (menu = GetMenu(over))) *window = over;
    return menu;
}

static DWORD WINAPI read_menus(void *data) {
    Reading *r = data;
    HMENU menu = menu_of(&r->window);
    AcquireSRWLockExclusive(&g_lock);
    if (g_menus_asked == r->number) g_menus_of = r->window;
    ReleaseSRWLockExclusive(&g_lock);
    if (!heard(r->window)) r->silent = true;
    else if (menu && GetMenuItemCount(menu) > 0) read_menu(r, menu, 0, L"", 0);
    else read_drawn(r);
    say_menus(r, r->silent ? "silent" : "done");
    free(r);
    return 0;
}

void bloodcast_menus_drop(void) {
    g_menus_asked++;
    AcquireSRWLockExclusive(&g_lock);
    Item *items = g_items;
    size_t n = g_item_count;
    g_items = NULL;
    g_item_count = 0;
    g_menus_since = 0;
    free(g_menus_told.data);
    g_menus_told = (Text){};
    ReleaseSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < n; i++) free_item(&items[i]);
    free(items);
}

// Starts reading the menus of the app that the palette was opened over. Returns 1, or 0 when there is none. Windows needs no permission.
uint64_t bloodcast_menus_read(void) {
    static CO_MTA_USAGE_COOKIE all;
    // What UI Automation gives is used by more than one thread.
    if (!all) CoIncrementMTAUsage(&all);
    bloodcast_menus_drop();
    HWND w = front_window(bloodcast_target());
    Reading *r = w ? calloc(1, sizeof *r) : NULL;
    if (!r) return 0;
    *r = (Reading){.number = g_menus_asked, .window = w, .until = GetTickCount64() + LONGEST};
    AcquireSRWLockExclusive(&g_lock);
    g_menus_since = GetTickCount64();
    ReleaseSRWLockExclusive(&g_lock);
    if (beside(read_menus, r)) return 1;
    free(r);
    return 0;
}

// Writes what was read since the last time, once: lines of a state, `more`, `slow`, `done` or `silent`, and of items with a number, the menus
// it is in, its title, its key as a character, two zeros, the keys held with it, and whether it has a tick.
uint64_t bloodcast_menus_found(uint8_t *out, size_t cap) {
    AcquireSRWLockExclusive(&g_lock);
    if (g_menus_since && GetTickCount64() - g_menus_since > SLOW) { add(&g_menus_told, "slow\n"); g_menus_since = 0; }
    uint64_t n = g_menus_told.len ? bc_give(g_menus_told.data, g_menus_told.len, out, cap) : 0;
    if (n && n <= cap) { free(g_menus_told.data); g_menus_told = (Text){}; }
    ReleaseSRWLockExclusive(&g_lock);
    return n;
}

typedef struct { Item item; HWND window, palette; char *sorry; } Choice;

static bool choose_listed(HWND w, const Item *i) {
    wchar_t keys[64];
    HMENU bar = GetMenu(w);
    MENUITEMINFOW is = {.cbSize = sizeof is, .fMask = MIIM_ID | MIIM_STATE};
    MENUINFO how = {.cbSize = sizeof how, .fMask = MIM_STYLE};
    if (!IsMenu(i->menu)) return false;
    bool opens = i->menu != bar;
    if (opens && !prepare(w, i->menu, i->above)) return false;
    // It may have moved since, or be another one now.
    int at = -1, n = GetMenuItemCount(i->menu);
    for (int k = 0; k < n && at < 0; k++) {
        int j = (i->at + k) % n;
        wchar_t *title = GetMenuItemInfoW(i->menu, (UINT)j, TRUE, &is) && is.wID == i->id ? title_of(i->menu, j, keys, 64) : NULL;
        if (title && !wcscmp(title, i->title)) at = j;
        free(title);
    }
    bool ok = at >= 0 && !(is.fState & MFS_DISABLED);
    if (ok) {
        bool by_place = bar && GetMenuInfo(bar, &how) && how.dwStyle & MNS_NOTIFYBYPOS;
        ok = by_place ? PostMessageW(w, WM_MENUCOMMAND, (WPARAM)at, (LPARAM)i->menu) : PostMessageW(w, WM_COMMAND, MAKEWPARAM(i->id, 0), 0);
    }
    if (opens) settle(w, i->menu);
    return ok;
}

static bool choose_drawn(IUIAutomationElement *e) {
    BOOL on = FALSE;
    if (FAILED(IUIAutomationElement_get_CurrentIsEnabled(e, &on)) || !on) return false;
    HRESULT how = E_FAIL;
    // One that holds others opens, for the user to go on in it.
    IUIAutomationExpandCollapsePattern *opens = (void *)pattern_of(e, UIA_ExpandCollapsePatternId, &IID_IUIAutomationExpandCollapsePattern);
    enum ExpandCollapseState state = ExpandCollapseState_LeafNode;
    if (opens) {
        IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(opens, &state);
        if (state != ExpandCollapseState_LeafNode) how = IUIAutomationExpandCollapsePattern_Expand(opens);
        IUIAutomationExpandCollapsePattern_Release(opens);
    }
    IUIAutomationInvokePattern *does = FAILED(how) ? (void *)pattern_of(e, UIA_InvokePatternId, &IID_IUIAutomationInvokePattern) : NULL;
    if (does) { how = IUIAutomationInvokePattern_Invoke(does); IUIAutomationInvokePattern_Release(does); }
    IUIAutomationTogglePattern *turns = FAILED(how) ? (void *)pattern_of(e, UIA_TogglePatternId, &IID_IUIAutomationTogglePattern) : NULL;
    if (turns) { how = IUIAutomationTogglePattern_Toggle(turns); IUIAutomationTogglePattern_Release(turns); }
    // It may be showing a question, and answer only after that.
    return SUCCEEDED(how) || how == (HRESULT)UIA_E_TIMEOUT;
}

static DWORD WINAPI choose(void *data) {
    Choice *c = data;
    wait_hidden(c->palette);
    bool ok = IsWindow(c->window);
    if (ok) {
        to_front(c->window);
        ok = c->item.element ? choose_drawn(c->item.element) : choose_listed(c->window, &c->item);
    }
    if (ok) free(c->sorry); else tell_later(c->sorry);
    free_item(&c->item);
    free(c);
    return 0;
}

// Chooses an item once the palette is out of the way, and says `sorry` when that does not work. Returns 1, or 0 when it is not known any more.
uint64_t bloodcast_menus_choose(uint64_t id, const uint8_t *sorry, size_t len) {
    Choice *c = calloc(1, sizeof *c);
    if (!c) abort();
    AcquireSRWLockShared(&g_lock);
    bool known = id / MOST_ITEMS == g_menus_asked && id % MOST_ITEMS < g_item_count;
    if (known) {
        c->item = g_items[id % MOST_ITEMS];
        c->item.title = _wcsdup(c->item.title);
        if (c->item.element) IUIAutomationElement_AddRef(c->item.element);
        c->window = g_menus_of;
    }
    ReleaseSRWLockShared(&g_lock);
    if (known) {
        c->palette = bc_palette();
        c->sorry = calloc(1, len + 1);
        if (c->sorry) memcpy(c->sorry, sorry, len);
        if (beside(choose, c)) return 1;
        free(c->sorry);
        free_item(&c->item);
    }
    free(c);
    return 0;
}
