// What the settings window needs besides drawing, which `settings_view.blood` does here as on Linux: its place, shortcuts
// typed into it, and choosing a file. What the user did there comes to Blood the way it does on a Mac.
#define COBJMACROS
#include "host.h"
#include <knownfolders.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdio.h>
#include <wchar.h>

#define NOWHERE (-1e6f)

// --- What the user did, one line for each: a key and a tab before what belongs to it

static SRWLOCK lock = SRWLOCK_INIT;
static char *told;
static size_t told_len;
// The thread of the windows, which has to look when something was told from another one.
static DWORD listener;

static void tell(const char *key, const char *value) {
    const size_t n = strlen(key) + strlen(value) + 2;
    AcquireSRWLockExclusive(&lock);
    char *more = realloc(told, told_len + n + 1);
    if (more) {
        told = more;
        snprintf(told + told_len, n + 1, "%s\t%s\n", key, value);
        told_len += n;
    }
    ReleaseSRWLockExclusive(&lock);
    if (listener) PostThreadMessageW(listener, WM_NULL, 0, 0);
}

// The next thing, or 0 when there is none.
uint64_t bloodcast_form_event(uint8_t *out, size_t cap) {
    listener = GetCurrentThreadId();
    AcquireSRWLockExclusive(&lock);
    const char *end = told_len ? memchr(told, '\n', told_len) : NULL;
    const size_t n = end ? (size_t)(end - told) : 0;
    if (n && n <= cap) {
        memcpy(out, told, n);
        memmove(told, end + 1, told_len -= n + 1);
    }
    ReleaseSRWLockExclusive(&lock);
    return n;
}

// --- The window

static bool is_ours(HWND w) {
    DWORD process = 0;
    return w && GetWindowThreadProcessId(w, &process) && process == GetCurrentProcessId();
}

// The palette and what else comes up is a WS_POPUP. Of the windows that Blood opens only Settings has a frame.
static BOOL CALLBACK is_settings(HWND w, LPARAM out) {
    wchar_t class[32];
    if (!is_ours(w) || !GetClassNameW(w, class, 32) || wcscmp(class, L"BloodUiWindowClass")) return TRUE;
    if ((GetWindowLongW(w, GWL_STYLE) & WS_CAPTION) != WS_CAPTION) return TRUE;
    *(HWND *)out = w;
    return FALSE;
}

static HWND settings(void) {
    HWND w = NULL;
    EnumWindows(is_settings, (LPARAM)&w);
    return w;
}

static float scale_of(HWND w) {
    const UINT dpi = GetDpiForWindow(w);
    return dpi ? (float)dpi / 96.0f : 1.0f;
}

static RECT room_at(HWND w) {
    MONITORINFO on = { .cbSize = sizeof on };
    if (!GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &on)) return (RECT){ 0 };
    return on.rcWork;
}

static LONG between(LONG least, LONG x, LONG most) { return x > most ? (most > least ? most : least) : x < least ? least : x; }

// It takes the place of the palette, also when that was only going to open there: with its top edge, and in the middle.
static void put_at_palette(HWND w) {
    HWND palette = bc_palette();
    RECT from, own;
    if (!palette || !GetWindowRect(palette, &from)) return;
    const RECT room = room_at(palette);
    if (room.right <= room.left) return;
    // On a display with another scale it gets another size, and has its place only after that.
    for (int i = 0; i < 2 && GetWindowRect(w, &own); i++) {
        const LONG wide = own.right - own.left, tall = own.bottom - own.top;
        const LONG x = between(room.left, (from.left + from.right - wide) / 2, room.right - wide), y = between(room.top, from.top, room.bottom - tall);
        SetWindowPos(w, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

// Before Settings is shown this gives it its place, and afterwards it brings it in front. Blood has the words itself.
void bloodcast_form_open(const uint8_t *text, size_t text_len) {
    (void)text, (void)text_len;
    HWND w = settings();
    if (!w) return;
    if (!IsWindowVisible(w)) return put_at_palette(w);
    if (IsIconic(w)) ShowWindow(w, SW_RESTORE);
    SetForegroundWindow(w);
}

// Blood draws the window.
void bloodcast_form_show(const uint8_t *text, size_t text_len) { (void)text, (void)text_len; }

// A Mac goes to the desktop that the windows of an app are on when the app comes in front. Windows shows a window on the
// desktop that is there, so Settings can stay where it is.
void bloodcast_settings_aside(void) {}
void bloodcast_settings_back(void) {}

// Where its middle and its top are, in points from the lower left, so what is further down is less.
float bloodcast_form_middle(void) {
    RECT r;
    HWND w = settings();
    return w && GetWindowRect(w, &r) ? (float)(r.left + r.right) / 2 / scale_of(w) : NOWHERE;
}

float bloodcast_form_top(void) {
    RECT r;
    HWND w = settings();
    return w && GetWindowRect(w, &r) ? -(float)r.top / scale_of(w) : NOWHERE;
}

float bloodcast_form_room(uint64_t side) {
    HWND w = settings();
    if (!w) return 0;
    const RECT r = room_at(w);
    const LONG sides[] = { r.left, -r.bottom, r.right - r.left, r.bottom - r.top };
    return side < 4 ? (float)sides[side] / scale_of(w) : 0;
}

// 1 the window is on screen, 2 it has the keyboard, 4 Bloodcast is the app in front, 8 no ordinary window of another app is
// above it, 16 all three of its buttons work.
uint64_t bloodcast_form_state(void) {
    HWND w = settings();
    if (!w) return 0;
    HWND front = GetForegroundWindow();
    const LONG style = GetWindowLongW(w, GWL_STYLE), buttons = WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    uint64_t state = (IsWindowVisible(w) && !IsIconic(w) ? 1 : 0) | (front == w ? 2 : 0) | (is_ours(front) ? 4 : 0) | ((style & buttons) == buttons ? 16 : 0);
    HWND above = w;
    while ((above = GetWindow(above, GW_HWNDPREV))) {
        if (!is_ours(above) && IsWindowVisible(above) && !IsIconic(above) && !(GetWindowLongW(above, GWL_EXSTYLE) & (WS_EX_TOPMOST | WS_EX_TOOLWINDOW))) break;
    }
    return state | (above ? 0 : 8);
}

// --- The palette turns into Settings, and Settings into the palette again. Two windows can't be one here, and their
// renderer has no way to fade: the one stays until the other is there.

static uint64_t turned;

// The palette is about to turn into Settings. Returns 0 when nobody sees it, and it only has to be hidden. Otherwise Blood
// hides it once Settings has covered its place.
uint64_t bloodcast_flow_start(void) {
    HWND palette = bc_palette();
    return palette && IsWindowVisible(palette) ? 1 : 0;
}

void bloodcast_flow_reset(void) { turned = 0; }
void bloodcast_flow_back(void) { turned = 1; }

// 1 once, when the palette can come and Settings can go.
uint64_t bloodcast_flow_state(void) {
    const uint64_t was = turned;
    turned = 0;
    return was;
}

// --- Recording a shortcut. The desktop takes those with the Windows key before any window hears of them, so they are
// caught on their way there. What was caught going down is caught going up, or it would be half a press to others.

#define KEY_TAB 9
#define KEY_ESCAPE 27
#define KEY_BACKSPACE 127
#define KEY_DELETE 0xF728
#define KEY_OTHER 0xF8FF // one that no shortcut can have

enum { WIN = 1, SHIFT = 2, ALT = 4, CTRL = 8 };

static bool recording;
static HHOOK hook;
static HWINEVENTHOOK front_hook;
// Where it is typed, unless Bloodcast was not in front at all, and whether the keyboard has left that.
static HWND typed_in;
static bool left;
// What was down before, and what went down since and was kept from everybody else.
static bool early[256], caught[256];

static uint32_t held(void) {
    static const struct { int key; uint32_t is; } all[] = { { VK_LWIN, WIN }, { VK_RWIN, WIN }, { VK_LSHIFT, SHIFT }, { VK_RSHIFT, SHIFT }, { VK_LMENU, ALT }, { VK_RMENU, ALT }, { VK_LCONTROL, CTRL }, { VK_RCONTROL, CTRL } };
    uint32_t mods = 0;
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) if (early[all[i].key] || caught[all[i].key]) mods |= all[i].is;
    return mods;
}

static bool is_modifier(DWORD key) { return key == VK_LWIN || key == VK_RWIN || (key >= VK_SHIFT && key <= VK_MENU) || (key >= VK_LSHIFT && key <= VK_RMENU); }

// Locks, and those for sound and the like, which do what they always do.
static bool is_of_keyboard(DWORD key) { return key == VK_CAPITAL || key == VK_NUMLOCK || key == VK_SCROLL || key == VK_SNAPSHOT || (key >= VK_BROWSER_BACK && key <= VK_LAUNCH_APP2); }

// A key as Blood has it, see `chord_of`.
static int32_t named(DWORD key) {
    if (key >= 'A' && key <= 'Z') return (int32_t)key + 32;
    if (key >= '0' && key <= '9') return (int32_t)key;
    if (key >= VK_F1 && key <= VK_F12) return 0xF704 + (int32_t)(key - VK_F1);
    switch (key) {
        case VK_TAB: return KEY_TAB;
        case VK_ESCAPE: return KEY_ESCAPE;
        case VK_SPACE: return ' ';
        case VK_BACK: return KEY_BACKSPACE;
        case VK_DELETE: return KEY_DELETE;
        case VK_UP: return 0xF700;
        case VK_DOWN: return 0xF701;
        case VK_LEFT: return 0xF702;
        case VK_RIGHT: return 0xF703;
        default: return KEY_OTHER;
    }
}

static void recorded(uint32_t mods, int32_t key) {
    if (key == KEY_ESCAPE && !mods) return tell("stop", "");
    // Tab goes on to the alias.
    if (key == KEY_TAB && !(mods & ~(uint32_t)SHIFT)) return tell("to_alias", "");
    if ((key == KEY_BACKSPACE || key == KEY_DELETE) && !mods) return tell("clear_keys", "");
    char text[32];
    snprintf(text, sizeof text, "%u %d", mods, (int)key);
    tell("chord", text);
}

static void let_go(void) {
    if (recording || !hook || memchr(caught, 1, sizeof caught)) return;
    UnhookWindowsHookEx(hook);
    hook = NULL;
}

static LRESULT CALLBACK key_moved(int code, WPARAM what, LPARAM at) {
    const KBDLLHOOKSTRUCT *k = (const KBDLLHOOKSTRUCT *)at;
    if (code != HC_ACTION || k->vkCode > 255) return CallNextHookEx(NULL, code, what, at);
    const DWORD key = k->vkCode;
    if (what == WM_KEYUP || what == WM_SYSKEYUP) {
        early[key] = false;
        if (!caught[key]) return CallNextHookEx(NULL, code, what, at);
        caught[key] = false;
        let_go();
        return 1;
    }
    // It repeats.
    if (caught[key]) return 1;
    HWND front = GetForegroundWindow();
    if (!recording || left || is_of_keyboard(key) || !(typed_in ? front == typed_in : is_ours(front))) return CallNextHookEx(NULL, code, what, at);
    if (early[key]) return 1;
    caught[key] = true;
    if (!is_modifier(key)) recorded(held(), named(key));
    return 1;
}

static void CALLBACK front_moved(HWINEVENTHOOK of, DWORD event, HWND w, LONG object, LONG child, DWORD thread, DWORD time) {
    (void)of, (void)event, (void)object, (void)child, (void)thread, (void)time;
    if (!recording || left || !typed_in || w == typed_in) return;
    left = true;
    tell("lost", "");
}

// While a shortcut is recorded, keys are for that alone.
void bloodcast_form_record(uint64_t on) {
    listener = GetCurrentThreadId();
    if (!on) {
        recording = false;
        typed_in = NULL;
        if (front_hook) UnhookWinEvent(front_hook);
        front_hook = NULL;
        return let_go();
    }
    if (recording) return;
    HWND front = GetForegroundWindow();
    typed_in = is_ours(front) ? front : NULL;
    left = false;
    for (int key = 0; key < 256; key++) early[key] = !caught[key] && (GetAsyncKeyState(key) & 0x8000);
    if (!hook) hook = SetWindowsHookExW(WH_KEYBOARD_LL, key_moved, GetModuleHandleW(NULL), 0);
    if (!hook) return tell("lost", "");
    recording = true;
    front_hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, NULL, front_moved, 0, 0, WINEVENT_OUTOFCONTEXT);
}

// --- Keys and buttons for the self-check

// There are no controls of the system in the window, so there is none to press.
uint64_t bloodcast_form_press(const uint8_t *name, size_t name_len) { (void)name, (void)name_len; return 0; }

static void hold(BYTE *keys, int key, int side, bool down) { if (down) keys[key] = keys[side] = 0x80; }

// `ch` and `mods` are as a Mac has them, where Cmd is 1. What Cmd does there, Ctrl does in a window here.
void bloodcast_form_key(uint64_t ch, uint64_t code, uint64_t mods) {
    (void)code; // where the key is on the keyboard of a Mac
    if (recording) return recorded((uint32_t)mods & 15, (int32_t)ch);
    HWND w = settings();
    if (!w) return;
    UINT key = ch == '\r' ? VK_RETURN : ch == 0xF729 ? VK_HOME : ch == 0xF72B ? VK_END : 0;
    for (UINT k = 1; k < 255 && !key; k++) if (!is_modifier(k) && named(k) == (int32_t)ch) key = k;
    const SHORT typed = key || ch > 0xFFFF ? -1 : VkKeyScanW((wchar_t)ch);
    if (typed != -1) {
        key = LOBYTE(typed);
        if (HIBYTE(typed) & 1) mods |= SHIFT;
    }
    BYTE was[256], keys[256] = { 0 };
    if (!GetKeyboardState(was)) return;
    hold(keys, VK_CONTROL, VK_LCONTROL, mods & (WIN | CTRL));
    hold(keys, VK_SHIFT, VK_LSHIFT, mods & SHIFT);
    hold(keys, VK_MENU, VK_LMENU, mods & ALT);
    const LPARAM at = 1 | (LPARAM)MapVirtualKeyW(key, MAPVK_VK_TO_VSC) << 16;
    const bool writes = ch >= ' ' && ch != 127 && ch < 0xD800 && !(mods & (WIN | CTRL | ALT));
    SetKeyboardState(keys);
    if (key) SendMessageW(w, WM_KEYDOWN, key, at);
    if (writes) SendMessageW(w, WM_CHAR, (WPARAM)ch, at);
    if (key) SendMessageW(w, WM_KEYUP, key, at | (LPARAM)3 << 30);
    SetKeyboardState(was);
}

// --- Choosing a file, in a window of the system. That has its own thread, or Bloodcast would stand still meanwhile.

typedef enum { AN_APP, A_FOLDER, AN_EXPORT } Choice;

typedef struct {
    Choice what;
    HWND over;
    LONG turn;
} Asked;

static volatile LONG choosing;
static DWORD chooses; // its thread
// Goes up when Settings closes. What is chosen after that is for nobody.
static volatile LONG turn;

static HRESULT choose(const Asked *a, wchar_t **path) {
    static const COMDLG_FILTERSPEC apps[] = { { L"*.exe; *.lnk", L"*.exe;*.lnk" } }, exports[] = { { L"*.json; *.rayconfig; *.tinycast", L"*.json;*.rayconfig;*.tinycast" } };
    IFileOpenDialog *d = NULL;
    IShellItem *item = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&d);
    if (FAILED(hr)) return hr;
    FILEOPENDIALOGOPTIONS how = 0;
    IFileOpenDialog_GetOptions(d, &how);
    how |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR | FOS_DONTADDTORECENT;
    how |= a->what == A_FOLDER ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST;
    // A shortcut is named like the app, which its program often isn't.
    if (a->what == AN_APP) how |= FOS_NODEREFERENCELINKS;
    hr = IFileOpenDialog_SetOptions(d, how);
    if (SUCCEEDED(hr) && a->what != A_FOLDER) hr = IFileOpenDialog_SetFileTypes(d, 1, a->what == AN_APP ? apps : exports);
    if (SUCCEEDED(hr) && a->what == AN_APP && SUCCEEDED(SHGetKnownFolderItem(&FOLDERID_CommonPrograms, KF_FLAG_DEFAULT, NULL, &IID_IShellItem, (void **)&item))) {
        IFileOpenDialog_SetDefaultFolder(d, item);
        IShellItem_Release(item), item = NULL;
    }
    if (SUCCEEDED(hr)) hr = IFileOpenDialog_Show(d, a->over);
    if (SUCCEEDED(hr)) hr = IFileOpenDialog_GetResult(d, &item);
    if (SUCCEEDED(hr)) hr = IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, path);
    if (item) IShellItem_Release(item);
    IFileOpenDialog_Release(d);
    return hr;
}

static void took(Choice what, wchar_t *path) {
    static const char *const keys[] = { "skipped", "leave_out", "import_file" };
    const wchar_t *said = path;
    if (what == AN_APP) {
        wchar_t *name = wcsrchr(path, L'\\'), *dot = wcsrchr(path, L'.');
        said = name ? name + 1 : path;
        if (dot > said) *dot = 0;
    }
    char *text = bc_utf8_path(said, NULL);
    if (text) tell(keys[what], text);
    free(text);
}

static DWORD WINAPI chooser(void *arg) {
    Asked *a = arg;
    wchar_t *path = NULL;
    const HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const HRESULT hr = SUCCEEDED(com) ? choose(a, &path) : com;
    InterlockedExchange(&choosing, 0);
    if (a->turn == turn) {
        if (SUCCEEDED(hr) && path) took(a->what, path);
        else if (hr != HRESULT_FROM_WIN32(ERROR_CANCELLED)) tell("no_chooser", "");
    }
    CoTaskMemFree(path);
    if (SUCCEEDED(com)) CoUninitialize();
    free(a);
    return 0;
}

static void ask(Choice what) {
    listener = GetCurrentThreadId();
    if (InterlockedCompareExchange(&choosing, 1, 0)) return;
    Asked *a = malloc(sizeof *a);
    HANDLE thread = NULL;
    if (a) {
        *a = (Asked){ .what = what, .over = settings(), .turn = turn };
        thread = CreateThread(NULL, 0, chooser, a, 0, &chooses);
    }
    if (thread) {
        CloseHandle(thread);
        return;
    }
    free(a);
    InterlockedExchange(&choosing, 0);
    tell("no_chooser", "");
}

void bloodcast_form_choose_app(void) { ask(AN_APP); }
void bloodcast_form_choose_folder(void) { ask(A_FOLDER); }
void bloodcast_form_choose_export(void) { ask(AN_EXPORT); }

// Blood asks in the window itself, as on Linux.
void bloodcast_form_ask_words(const uint8_t *name, size_t name_len, uint64_t wrong) { (void)name, (void)name_len, (void)wrong; }

// 1 when something in the window is not finished, or it waits in the taskbar.
uint64_t bloodcast_form_busy(void) {
    if (choosing) return 1;
    HWND w = settings();
    return w && IsIconic(w) ? 1 : 0;
}

static BOOL CALLBACK cancel(HWND w, LPARAM unused) {
    (void)unused;
    PostMessageW(w, WM_COMMAND, IDCANCEL, 0);
    return TRUE;
}

// The window is gone already. A chooser goes with it.
void bloodcast_form_close(void) {
    InterlockedIncrement(&turn);
    if (choosing) EnumThreadWindows(chooses, cancel, 0);
    if (recording) bloodcast_form_record(0);
}
