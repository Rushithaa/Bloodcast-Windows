// The app as a whole: that there is only one, how it starts and rests, its icon in the taskbar, and what it says.
#define _CRT_SECURE_NO_WARNINGS
#include "host.h"
#include <ctype.h>
#include <malloc.h>
#include <math.h>
#include <mmsystem.h>
#include <sddl.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <shobjidl.h>
#include <stdarg.h>
#include <stdio.h>
#include <tlhelp32.h>
// Without its constants, which two files of one program would then both have.
#define __UIA_OtherConstants_MODULE_DEFINED__
#include <uiautomationcore.h>
#include <uiautomationcoreapi.h>
#include <wchar.h>
#include <windowsx.h>

#define HOST_CLASS L"BloodcastHost"
#define SAID_CLASS L"BloodcastSaid"
#define OWN_KEY L"Software\\Bloodcast"
#define RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
// Where Task Manager and Settings note which of those the user turned off.
#define RUN_ALLOWED_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run"

enum { MENU_OPEN = 1, MENU_QUIT = 6 };
enum { ERRAND = 0x626C6463, LONGEST_ERRAND = 4096 };
enum { DONE = 1, NOT_KNOWN = 2 };
enum { WM_TRAY = WM_APP + 1, WM_LARGE = WM_APP + 2 };
enum { TIMER_TRIM = 1, TIMER_SAID = 2 };
enum { TRIM_AFTER_MS = 60000 };

static DWORD main_thread;
static HWND host_window(void);

static char *text_of(const uint8_t *bytes, size_t len) {
    char *out = malloc(len + 1);
    if (!out) abort();
    if (len) memcpy(out, bytes, len);
    out[len] = 0;
    return out;
}

static char *format(const char *how, ...) {
    va_list args;
    va_start(args, how);
    int n = _vscprintf(how, args);
    va_end(args);
    char *out = malloc((size_t)(n < 0 ? 0 : n) + 1);
    if (!out) abort();
    *out = 0;
    va_start(args, how);
    if (n > 0) vsnprintf(out, (size_t)n + 1, how, args);
    va_end(args);
    return out;
}

// --- What it was started with

static const char *start_word(int i) {
    static char **all;
    static int n;
    if (!all) {
        wchar_t **wide = CommandLineToArgvW(GetCommandLineW(), &n);
        if (!wide) n = 0;
        all = calloc((size_t)n + 1, sizeof *all);
        if (!all) abort();
        for (int k = 0; k < n; k++) all[k] = bc_utf8(wide[k], NULL);
        LocalFree(wide);
    }
    return i < n ? all[i] : NULL;
}

static bool started_as(const char *word) {
    const char *first = start_word(1);
    return first && !strcmp(first, word);
}

static bool only_checks(void) { return GetEnvironmentVariableW(L"BLOODCAST_VERIFY_DIR", NULL, 0) > 1; }

static const wchar_t *own_path(void) {
    static wchar_t path[32768];
    if (!*path && !GetModuleFileNameW(NULL, path, ARRAYSIZE(path))) *path = 0;
    return path;
}

// A file beside the program, with memory of its own.
static wchar_t *beside(const wchar_t *name) {
    const wchar_t *path = own_path(), *cut = wcsrchr(path, L'\\');
    size_t folder = cut ? (size_t)(cut - path) + 1 : 0;
    wchar_t *out = calloc(folder + wcslen(name) + 1, sizeof *out);
    if (!out) abort();
    wmemcpy(out, path, folder);
    wcscpy(out + folder, name);
    return out;
}

static bool is_there(const wchar_t *path) { return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES; }

static const uint8_t package[] = {
#embed "../../package.blood"
};

static void own_version(char *out, size_t cap) {
    static const char key[] = "version: \"";
    *out = 0;
    for (size_t at = 0; at + sizeof key < sizeof package; at++) {
        if (memcmp(package + at, key, sizeof key - 1)) continue;
        const uint8_t *from = package + at + sizeof key - 1, *end = memchr(from, '"', sizeof package - (size_t)(from - package));
        if (end) snprintf(out, cap, "%.*s", (int)(end - from), (const char *)from);
        return;
    }
}

// Writes the version, or nothing when it was not installed but built here: then it stands beside what it was built from.
uint64_t bloodcast_version(uint8_t *out, size_t cap) {
    wchar_t *source = beside(L"package.blood");
    bool built = is_there(source);
    free(source);
    if (built) return 0;
    char text[32];
    own_version(text, sizeof text);
    return bc_give(text, strlen(text), out, cap);
}

// --- Languages

static void update_tip(void);
static void bloodcast_words_changed(void) { update_tip(); }
#include "../told.h"
#include "../words.inc"

static wchar_t *in_own_words(const char *english) {
    size_t len;
    const char *text = bloodcast_translated(english, &len);
    return bc_wide(text, len);
}

// Where the languages are, and in a new line the ones Windows is set to, the most wanted first.
uint64_t bloodcast_tongues(uint8_t *out, size_t cap) {
    wchar_t *folder = beside(L"languages");
    char *where = bc_utf8_path(folder, NULL), *all = format("%s\n", where ? where : "");
    ULONG count = 0, size = 0;
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, NULL, &size) && size) {
        wchar_t *names = calloc(size, sizeof *names);
        if (names && GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, names, &size)) {
            for (const wchar_t *at = names; *at; at += wcslen(at) + 1) {
                char *one = bc_utf8(at, NULL), *longer = format("%s%s%s", all, at == names ? "" : " ", one);
                free(one), free(all);
                all = longer;
            }
        }
        free(names);
    }
    uint64_t n = bc_give(all, strlen(all), out, cap);
    free(all), free(where), free(folder);
    return n;
}

// --- The lock: a named object that is there as long as a Bloodcast is. The window of the one that has it is the door
// through which later starts reach it.

static HANDLE lock;
static bool reopened;
static uint64_t chosen_row;
static char *wanted; // a link, or the words of `bloodcast open`

// Another user can have a Bloodcast in the same session, which is none of ours.
static const wchar_t *door_name(void) {
    static wchar_t name[256];
    if (*name) return name;
    HANDLE token;
    union { TOKEN_USER user; uint8_t room[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]; } who;
    DWORD size;
    wchar_t *sid = NULL;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        if (GetTokenInformation(token, TokenUser, &who, sizeof who, &size)) ConvertSidToStringSidW(who.user.User.Sid, &sid);
        CloseHandle(token);
    }
    swprintf(name, ARRAYSIZE(name), L"Local\\Bloodcast-%ls", sid ? sid : L"somebody");
    LocalFree(sid);
    return name;
}

// Whether this one has the lock now. False when another Bloodcast has it.
static bool open_door(void) {
    if (!lock) {
        lock = CreateMutexW(NULL, FALSE, door_name());
        if (lock && GetLastError() == ERROR_ALREADY_EXISTS) CloseHandle(lock), lock = NULL;
        if (!lock) return false;
    }
    SetWindowTextW(host_window(), door_name());
    return true;
}

// From here on this one listens to nobody, so that a Bloodcast that starts now waits for its end instead of leaving to it.
static void shut_door(void) {
    if (lock) SetWindowTextW(host_window(), L"");
}

// Tells the Bloodcast that runs. False when none does, or it did not understand.
static bool tell_other(const char *what) {
    HWND other = FindWindowW(HOST_CLASS, door_name());
    if (!other) return false;
    DWORD process = 0;
    GetWindowThreadProcessId(other, &process);
    // It may take the keyboard, as the user has just started this.
    AllowSetForegroundWindow(process);
    COPYDATASTRUCT said = { .dwData = ERRAND, .cbData = (DWORD)strlen(what), .lpData = (void *)what };
    DWORD_PTR done = 0;
    return SendMessageTimeoutW(other, WM_COPYDATA, 0, (LPARAM)&said, SMTO_ABORTIFHUNG, 3000, &done) && done == DONE;
}

static void wait_for_end(void) {
    for (int i = 0; i < 300; i++) {
        HANDLE other = OpenMutexW(SYNCHRONIZE, FALSE, door_name());
        if (!other) return;
        CloseHandle(other);
        Sleep(10);
    }
}

// A shortcut that is pressed while there is no window to send it to. hotkeys.c can have a real one.
__attribute__((weak)) bool bc_hotkey_pressed(uint64_t id) { return false; }

static bool press(uint64_t id) {
    if (!id || id > 0xBFFF) return false;
    HWND palette = bc_palette();
    return palette ? PostMessageW(palette, WM_HOTKEY, (WPARAM)id, 0) : bc_hotkey_pressed(id);
}

static bool do_as_told(const char *what) {
    if (!strcmp(what, "nothing")) return true;
    if (!strcmp(what, "toggle")) {
        // While it rests there is nothing to hide.
        if (!press(1)) reopened = true;
    } else if (!strncmp(what, "press ", 6)) return press(strtoull(what + 6, NULL, 10));
    else if (!strncmp(what, "open ", 5)) {
        free(wanted);
        wanted = _strdup(what + 5);
    } else if (!strcmp(what, "quit")) chosen_row = MENU_QUIT;
    else if (!strcmp(what, "show")) reopened = true;
    else return false;
    return true;
}

// Takes what was asked for since, for `wanted_by` in links.blood. With no room for it, only its length.
uint64_t bloodcast_wanted(uint8_t *out, size_t cap) {
    uint64_t n = wanted ? strlen(wanted) : 0;
    if (!n || n > cap) return n;
    memcpy(out, wanted, n);
    free(wanted);
    wanted = NULL;
    return n;
}

uint64_t bloodcast_reopened(void) {
    bool was = reopened;
    reopened = false;
    return was;
}

// --- Starting

static const char help[] =
    "Bloodcast, a launcher\n\n"
    "  bloodcast            show it\n"
    "  bloodcast toggle     show or hide it\n"
    "  bloodcast search TEXT\n"
    "  bloodcast open VIEW [TEXT]\n"
    "                       look in clipboard, files, screenshots, snippets, emoji, windows,\n"
    "                       bookmarks, projects, processes, notes, downloads or examples\n"
    "  bloodcast settings   open the settings\n"
    "  bloodcast quit       end it\n"
    "  bloodcast --version\n";

// What this process was started to show, as `do_as_told` takes it: the rest of its words, or a link. Otherwise NULL.
static char *errand(void) {
    const char *first = start_word(1);
    if (!first || only_checks()) return NULL;
    bool open = !strcmp(first, "open");
    if (!open && strcmp(first, "search") && strcmp(first, "settings") && _strnicmp(first, "bloodcast:", 10)) return NULL;
    char *line = _strdup(open ? "open" : "open ");
    for (int i = open ? 2 : 1; start_word(i); i++) {
        char *longer = format("%s%s%s", line, i > 1 ? " " : "", start_word(i));
        free(line);
        line = longer;
    }
    if (open && !start_word(2)) free(line), line = _strdup("open search");
    size_t n = strlen(line);
    if (n > LONGEST_ERRAND) {
        for (n = LONGEST_ERRAND; n && ((uint8_t)line[n] & 0xC0) == 0x80;) n--;
        line[n] = 0;
    }
    for (char *c = line; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
    return line;
}

// A program for windows has no console of its own. What it has to say goes to the one it was started from, unless it is
// led elsewhere already.
static void find_console(void) {
    static bool looked;
    if (looked) return;
    looked = true;
    const DWORD which[] = { STD_OUTPUT_HANDLE, STD_ERROR_HANDLE };
    bool needs[2];
    for (int i = 0; i < 2; i++) {
        HANDLE is = GetStdHandle(which[i]);
        needs[i] = !is || is == INVALID_HANDLE_VALUE || GetFileType(is) == FILE_TYPE_UNKNOWN;
    }
    if ((!needs[0] && !needs[1]) || !AttachConsole(ATTACH_PARENT_PROCESS)) return;
    for (int i = 0; i < 2; i++) {
        if (!needs[i]) continue;
        HANDLE to = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (to != INVALID_HANDLE_VALUE) SetStdHandle(which[i], to);
    }
}

static void print_to(DWORD which, const char *text) {
    find_console();
    HANDLE to = GetStdHandle(which);
    DWORD done, mode;
    if (!to || to == INVALID_HANDLE_VALUE) return;
    if (GetConsoleMode(to, &mode)) {
        wchar_t *wide = bc_wide(text, strlen(text));
        if (wide) WriteConsoleW(to, wide, (DWORD)wcslen(wide), &done, NULL);
        free(wide);
    } else WriteFile(to, text, (DWORD)strlen(text), &done, NULL);
}

// Whether this process has done all it was started for: it said something, or told the Bloodcast that runs.
uint64_t bloodcast_reader(void) {
    if (only_checks()) return find_console(), 0;
    const char *first = start_word(1);
    if (!first || started_as("--autostart")) return 0;
    if (started_as("--version") || started_as("-v")) {
        char text[32];
        own_version(text, sizeof text);
        char *line = format("Bloodcast %s\n", text);
        print_to(STD_OUTPUT_HANDLE, line);
        free(line);
        return 1;
    }
    if (started_as("--help") || started_as("-h") || started_as("help")) return print_to(STD_OUTPUT_HANDLE, help), 1;
    if (started_as("quit")) {
        if (tell_other("quit")) wait_for_end();
        return 1;
    }
    char *line = errand();
    if (!line && started_as("press") && start_word(2)) line = format("press %s", start_word(2));
    if (!line && (started_as("toggle") || started_as("show"))) line = _strdup(first);
    if (!line) {
        char *sorry = format("bloodcast: I don't know \"%s\"\n\n%s", first, help);
        print_to(STD_ERROR_HANDLE, sorry);
        free(sorry);
        return 1;
    }
    bool told = tell_other(line);
    free(line);
    return told;
}

// When another Bloodcast is running, has it show its palette and returns 1.
uint64_t bloodcast_hand_over(void) {
    char *line = errand();
    if (!line) line = _strdup(started_as("--autostart") ? "nothing" : "show");
    bool alone = false;
    for (int i = 0; i < 40 && !(alone = open_door()); i++) {
        // It may be just starting, or just ending.
        if (tell_other(line)) break;
        Sleep(50);
    }
    free(line);
    return !alone;
}

uint64_t bloodcast_opened_at_login(void) { return started_as("--autostart"); }

static DWORD WINAPI load_ahead(void *unused) {
    // What the first window needs, and its making would wait for. Nothing is lost where one is missing.
    static const wchar_t *const names[] = { L"d3d12.dll", L"dxgi.dll", L"dcomp.dll", L"dwrite.dll", L"windowscodecs.dll" };
    for (size_t i = 0; i < ARRAYSIZE(names); i++) LoadLibraryExW(names[i], NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return 0;
}

void bloodcast_hurry(void) {
    HANDLE thread = CreateThread(NULL, 0, load_ahead, NULL, 0, NULL);
    if (thread) CloseHandle(thread);
}

// The first thing at a start.
void bloodcast_begin(void) {
    main_thread = GetCurrentThreadId();
    // The window does the same, but sizes are asked for before there is one.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    SetCurrentProcessExplicitAppUserModelID(L"Bloodcast.Bloodcast");
    if (!start_word(1)) bloodcast_hurry();
}

static void leave_tray(void);
static void at_the_end(void) {
    leave_tray();
    shut_door();
}

void bloodcast_start(void) {
    atexit(at_the_end);
    if (only_checks()) return;
    open_door();
    char *line = errand();
    if (line) do_as_told(line);
    free(line);
}

// --- The main loop, which waits in `blood_ui_poll` and `blood_ui_wait`. Both wake for any message to this thread.

static void wake_loop(void) { PostThreadMessageW(main_thread ? main_thread : GetCurrentThreadId(), WM_NULL, 0, 0); }

void bloodcast_turn(void) {
    // `rest` in rest.blood asks for `bloodcast_reopened` itself. With a window it is the same as choosing it in the menu.
    if (reopened && !chosen_row && bc_palette()) reopened = false, chosen_row = MENU_OPEN, wake_loop();
}

void bloodcast_offscreen_turn(void) {
    MSG message;
    while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) TranslateMessage(&message), DispatchMessageW(&message);
}

// Called with 1 when the palette went away, and with 0 before it comes.
void bloodcast_rest(uint64_t rest) {
    HWND host = host_window();
    KillTimer(host, TIMER_TRIM);
    if (!rest) return;
    _heapmin();
    SetTimer(host, TIMER_TRIM, TRIM_AFTER_MS, NULL);
}

// --- Resting: a new Bloodcast takes the place of this one, and gets what it knows in memory that both have.

// What the clipboard history keeps beside its text has to go along, and only clipboard.c can tell it. Until that has
// these two nothing is handed over, and Bloodcast stays as it is.
__attribute__((weak)) uint64_t bc_clipboard_pack(uint8_t *out, size_t cap) { return UINT64_MAX; }
__attribute__((weak)) void bc_clipboard_unpack(const uint8_t *bytes, size_t len) {}
__attribute__((weak)) bool bc_under_way(void) { return false; }

typedef struct {
    volatile LONG state; // 0 offered, 1 taken by the new one, 2 taken back by the old one
    uint64_t text, more;
    HANDLE ready;
    uint8_t bytes[];
} Carried;

static Carried *carried;
static ULONGLONG gave_up;
enum { TRY_AGAIN_MS = 3600 * 1000, TAKES_MS = 10000 };

uint64_t bloodcast_busy(void) {
    if (!lock || (gave_up && GetTickCount64() - gave_up < TRY_AGAIN_MS) || bc_clipboard_pack(NULL, 0) == UINT64_MAX || bc_under_way()) return 1;
    LASTINPUTINFO last = { .cbSize = sizeof last };
    return GetLastInputInfo(&last) && GetTickCount() - last.dwTime < 5000;
}

static bool start_anew(HANDLE memory, HANDLE ready, PROCESS_INFORMATION *made) {
    HANDLE goes[] = { memory, ready, lock };
    SIZE_T size = 0;
    size_t cap = wcslen(own_path()) + 3;
    InitializeProcThreadAttributeList(NULL, 1, 0, &size);
    STARTUPINFOEXW how = { .StartupInfo.cb = sizeof how, .lpAttributeList = malloc(size) };
    wchar_t numbers[64], *line = calloc(cap, sizeof *line);
    bool ok = false;
    if (how.lpAttributeList && line && InitializeProcThreadAttributeList(how.lpAttributeList, 1, 0, &size)) {
        swprintf(numbers, ARRAYSIZE(numbers), L"%llu %llu", (unsigned long long)(uintptr_t)memory, (unsigned long long)(uintptr_t)lock);
        swprintf(line, cap, L"\"%ls\"", own_path());
        SetEnvironmentVariableW(L"BLOODCAST_CARRIED", numbers);
        ok = SetHandleInformation(lock, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)
            && UpdateProcThreadAttribute(how.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, goes, sizeof goes, NULL, NULL)
            && CreateProcessW(own_path(), line, NULL, NULL, TRUE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL, &how.StartupInfo, made);
        SetHandleInformation(lock, HANDLE_FLAG_INHERIT, 0);
        SetEnvironmentVariableW(L"BLOODCAST_CARRIED", NULL);
        DeleteProcThreadAttributeList(how.lpAttributeList);
    }
    free(how.lpAttributeList), free(line);
    return ok;
}

// Starts anew, resting, with `keep`. Comes back, with nothing changed, when that did not work.
uint64_t bloodcast_renew(const uint8_t *keep, size_t len) {
    uint64_t more = bc_clipboard_pack(NULL, 0);
    if (!lock || more == UINT64_MAX) return 0;
    uint64_t size = sizeof(Carried) + len + more;
    SECURITY_ATTRIBUTES goes_on = { sizeof goes_on, NULL, TRUE };
    HANDLE memory = CreateFileMappingW(INVALID_HANDLE_VALUE, &goes_on, PAGE_READWRITE, (DWORD)(size >> 32), (DWORD)size, NULL);
    HANDLE ready = CreateEventW(&goes_on, TRUE, FALSE, NULL);
    Carried *all = memory ? MapViewOfFile(memory, FILE_MAP_ALL_ACCESS, 0, 0, 0) : NULL;
    PROCESS_INFORMATION made = {};
    bool taken = false;
    if (all && ready) {
        all->text = len, all->more = more, all->ready = ready;
        if (len) memcpy(all->bytes, keep, len);
        if (!more || bc_clipboard_pack(all->bytes + len, more) == more) {
            shut_door();
            if (start_anew(memory, ready, &made)) {
                HANDLE either[] = { ready, made.hProcess };
                WaitForMultipleObjects(2, either, FALSE, TAKES_MS);
                // Only one of the two goes on, also when it comes just now.
                taken = InterlockedCompareExchange(&all->state, 2, 0) == 1 && WaitForSingleObject(made.hProcess, 0) == WAIT_TIMEOUT;
                if (!taken) TerminateProcess(made.hProcess, 1);
            }
        }
    }
    if (taken) leave_tray(), ExitProcess(0);
    if (made.hProcess) CloseHandle(made.hProcess), CloseHandle(made.hThread);
    if (all) UnmapViewOfFile(all);
    if (memory) CloseHandle(memory);
    if (ready) CloseHandle(ready);
    gave_up = GetTickCount64();
    open_door();
    return 0;
}

// 0 for an ordinary start, 1 when this one takes the place of another, 2 when that other one went on by itself.
uint64_t bloodcast_renewed(void) {
    wchar_t numbers[64];
    DWORD n = GetEnvironmentVariableW(L"BLOODCAST_CARRIED", numbers, ARRAYSIZE(numbers));
    SetEnvironmentVariableW(L"BLOODCAST_CARRIED", NULL);
    unsigned long long memory, old_lock;
    if (!n || n >= ARRAYSIZE(numbers) || swscanf(numbers, L"%llu %llu", &memory, &old_lock) != 2) return 0;
    Carried *all = MapViewOfFile((HANDLE)(uintptr_t)memory, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    if (!all) return 0;
    CloseHandle((HANDLE)(uintptr_t)memory);
    HANDLE ready = all->ready;
    if (InterlockedCompareExchange(&all->state, 1, 0) != 0) return 2;
    lock = (HANDLE)(uintptr_t)old_lock;
    SetHandleInformation(lock, HANDLE_FLAG_INHERIT, 0);
    SetEvent(ready);
    CloseHandle(ready);
    open_door();
    carried = all;
    return 1;
}

// Writes what `bloodcast_renew` was given and lets go of it. When `out` is too small it only returns the length.
uint64_t bloodcast_carried(uint8_t *out, size_t cap) {
    if (!carried) return 0;
    uint64_t n = carried->text;
    if (n > cap) return n;
    if (n) memcpy(out, carried->bytes, n);
    if (carried->more) bc_clipboard_unpack(carried->bytes + n, carried->more);
    UnmapViewOfFile(carried);
    carried = NULL;
    return n;
}

// --- Its icon in the taskbar, and the menu behind it

typedef struct { uint32_t id, key, mods; wchar_t *label; } Row; // no label for a line between two
static Row rows[32];
static int row_count;
static uint64_t shown; // 0 no, 1 yes, 2 dimmed
static bool in_tray;
static HICON tray_icon;
static UINT taskbar_made;
enum { TRAY_ID = 1 };

static const wchar_t *key_name(uint32_t key) {
    static wchar_t name[32];
    *name = 0;
    if (key == ' ') return L"Space";
    if (key >= 0xF704 && key <= 0xF71B) return swprintf(name, ARRAYSIZE(name), L"F%u", key - 0xF703), name;
    static const struct { uint32_t key; UINT code; bool extended; } others[] = {
        { 0xF700, VK_UP, true }, { 0xF701, VK_DOWN, true }, { 0xF702, VK_LEFT, true }, { 0xF703, VK_RIGHT, true }, { 0xF727, VK_INSERT, true }, { 0xF728, VK_DELETE, true },
        { 0xF729, VK_HOME, true }, { 0xF72B, VK_END, true }, { 0xF72C, VK_PRIOR, true }, { 0xF72D, VK_NEXT, true }, { '\t', VK_TAB }, { '\r', VK_RETURN }, { 8, VK_BACK }, { 27, VK_ESCAPE } };
    for (size_t i = 0; i < ARRAYSIZE(others); i++) {
        if (others[i].key != key) continue;
        GetKeyNameTextW((LONG)(MapVirtualKeyW(others[i].code, MAPVK_VK_TO_VSC) << 16 | (others[i].extended ? 1u << 24 : 0)), name, ARRAYSIZE(name));
        return name;
    }
    name[0] = key < 0x10000 ? (wchar_t)key : 0, name[1] = 0;
    CharUpperW(name);
    return name;
}

static wchar_t *row_label(const char *words, uint32_t key, uint32_t mods) {
    wchar_t *text = bc_wide(words, strlen(words));
    if (!text) return NULL;
    wchar_t *out = calloc(wcslen(text) * 2 + 80, sizeof *out), *to = out;
    if (!out) abort();
    for (const wchar_t *c = text; *c; c++) {
        // One `&` would underline the letter after it.
        if (*c == L'&') *to++ = L'&';
        *to++ = *c;
    }
    free(text);
    if (!key) return out;
    *to++ = L'\t';
    if (mods & 1) wcscat(out, L"Win+");
    if (mods & 8) wcscat(out, L"Ctrl+");
    if (mods & 4) wcscat(out, L"Alt+");
    if (mods & 2) wcscat(out, L"Shift+");
    return wcscat(out, key_name(key));
}

// Cuts `*rest` at the next `end` and returns what was before it, or NULL when nothing is left.
static char *part(char **rest, char end) {
    char *from = *rest, *at = from ? strchr(from, end) : NULL;
    if (at) *at++ = 0;
    *rest = at;
    return from;
}

// Takes the rows of the menu behind the icon: lines of number, key, modifiers and words. An empty one is a line. There is
// no menu bar here for the other two.
uint64_t bloodcast_set_menus(const uint8_t *app, size_t app_len, const uint8_t *help_rows, size_t help_len, const uint8_t *icon, size_t icon_len) {
    for (int i = 0; i < row_count; i++) free(rows[i].label);
    row_count = 0;
    char *text = text_of(icon, icon_len), *rest = text;
    for (char *line; (line = part(&rest, '\n')) && row_count < (int)ARRAYSIZE(rows);) {
        if (!*line) {
            // The text ends with a line end.
            if (rest) rows[row_count++] = (Row){};
            continue;
        }
        char *id = part(&line, '\t'), *key = part(&line, '\t'), *mods = part(&line, '\t');
        if (!line) continue;
        Row r = { .id = strtoul(id, NULL, 10), .key = strtoul(key, NULL, 10), .mods = strtoul(mods, NULL, 10) };
        r.label = row_label(line, r.key, r.mods);
        if (r.label) rows[row_count++] = r;
    }
    free(text);
    return 1;
}

static void show_menu(HWND window, int x, int y) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    for (int i = 0; i < row_count; i++) AppendMenuW(menu, rows[i].label ? MF_STRING : MF_SEPARATOR, rows[i].id, rows[i].label);
    SetMenuDefaultItem(menu, MENU_OPEN, FALSE);
    UINT how = TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | (GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN) | (words_right ? TPM_LAYOUTRTL : 0);
    // Without this, and the message after it, the menu would not go when something else is clicked.
    SetForegroundWindow(window);
    uint64_t row = (uint64_t)TrackPopupMenuEx(menu, how, x, y, window, NULL);
    PostMessageW(window, WM_NULL, 0, 0);
    DestroyMenu(menu);
    if (row) chosen_row = row;
}

// Blood puts no icon in the program, so this is its own from assets/windows. The next larger one is made smaller.
static HICON own_icon(int side) {
    static const uint8_t px16[] = {
#embed "../../assets/windows/icon-16.png"
    }, px20[] = {
#embed "../../assets/windows/icon-20.png"
    }, px24[] = {
#embed "../../assets/windows/icon-24.png"
    }, px32[] = {
#embed "../../assets/windows/icon-32.png"
    }, px40[] = {
#embed "../../assets/windows/icon-40.png"
    }, px48[] = {
#embed "../../assets/windows/icon-48.png"
    }, px64[] = {
#embed "../../assets/windows/icon-64.png"
    };
    static const struct { int side; const uint8_t *bytes; DWORD len; } sizes[] = { { 16, px16, sizeof px16 }, { 20, px20, sizeof px20 }, { 24, px24, sizeof px24 }, { 32, px32, sizeof px32 }, { 40, px40, sizeof px40 }, { 48, px48, sizeof px48 }, { 64, px64, sizeof px64 } };
    size_t i = 0;
    while (i < ARRAYSIZE(sizes) - 1 && sizes[i].side < side) i++;
    return CreateIconFromResourceEx((BYTE *)sizes[i].bytes, sizes[i].len, TRUE, 0x00030000, side, side, LR_DEFAULTCOLOR);
}

// At half its strength while the clipboard history is paused.
static HICON make_icon(bool dim) {
    int side = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem());
    HICON icon = own_icon(side);
    ICONINFO parts;
    if (!dim || !icon || !GetIconInfo(icon, &parts)) return icon;
    BITMAPINFO how = { .bmiHeader = { sizeof how.bmiHeader, side, -side, 1, 32, BI_RGB } };
    uint32_t *px = malloc((size_t)side * (size_t)side * 4);
    HDC screen = GetDC(NULL);
    HICON dimmed = NULL;
    if (px && parts.hbmColor && GetDIBits(screen, parts.hbmColor, 0, (UINT)side, px, &how, DIB_RGB_COLORS)) {
        for (int i = 0; i < side * side; i++) px[i] = (px[i] & 0xFFFFFF) | px[i] >> 25 << 24;
        SetDIBits(screen, parts.hbmColor, 0, (UINT)side, px, &how, DIB_RGB_COLORS);
        dimmed = CreateIconIndirect(&parts);
    }
    ReleaseDC(NULL, screen);
    free(px);
    DeleteObject(parts.hbmColor), DeleteObject(parts.hbmMask);
    if (dimmed) DestroyIcon(icon), icon = dimmed;
    return icon;
}

static NOTIFYICONDATAW about_tray(void) {
    NOTIFYICONDATAW about = { .cbSize = sizeof about, .hWnd = host_window(), .uID = TRAY_ID, .uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP, .uCallbackMessage = WM_TRAY, .hIcon = tray_icon };
    wchar_t *paused = shown == 2 ? in_own_words("Clipboard history is paused") : NULL;
    _snwprintf(about.szTip, ARRAYSIZE(about.szTip) - 1, paused ? L"Bloodcast\n%ls" : L"Bloodcast", paused);
    free(paused);
    return about;
}

static void update_tip(void) {
    if (!in_tray) return;
    NOTIFYICONDATAW about = about_tray();
    Shell_NotifyIconW(NIM_MODIFY, &about);
}

static void enter_tray(void) {
    NOTIFYICONDATAW about = about_tray();
    // Windows also says that the taskbar is new when it only changed its size, and then the icon is still there.
    in_tray = Shell_NotifyIconW(NIM_MODIFY, &about) || Shell_NotifyIconW(NIM_ADD, &about);
    about.uVersion = NOTIFYICON_VERSION_4;
    if (in_tray) Shell_NotifyIconW(NIM_SETVERSION, &about);
}

static void leave_tray(void) {
    if (!in_tray) return;
    NOTIFYICONDATAW about = { .cbSize = sizeof about, .hWnd = host_window(), .uID = TRAY_ID };
    Shell_NotifyIconW(NIM_DELETE, &about);
    in_tray = false;
}

// Shows (1) or hides (0) the icon in the taskbar, or dims it (2). Returns whether it is there.
uint64_t bloodcast_menu_icon(uint64_t show) {
    if (show == shown && (in_tray || !show)) return in_tray;
    shown = show;
    if (!show) return leave_tray(), 0;
    HICON before = tray_icon;
    tray_icon = make_icon(show == 2);
    enter_tray();
    if (before) DestroyIcon(before);
    return in_tray;
}

uint64_t bloodcast_menu_choice(void) {
    uint64_t row = chosen_row;
    chosen_row = 0;
    if (row == MENU_QUIT) shut_door();
    return row;
}

// --- The window that hears all this, which nobody sees

static LRESULT CALLBACK host_hears(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (taskbar_made && message == taskbar_made) {
        // The taskbar is new, and knows nothing of the icon.
        in_tray = false;
        if (shown) enter_tray();
        return 0;
    }
    switch (message) {
    case WM_COPYDATA: {
        const COPYDATASTRUCT *said = (const COPYDATASTRUCT *)l;
        if (said->dwData != ERRAND || said->cbData > LONGEST_ERRAND + 16) return 0;
        char *line = text_of(said->lpData, said->cbData);
        bool ok = do_as_told(line);
        free(line);
        return ok ? DONE : NOT_KNOWN;
    }
    case WM_TRAY:
        switch (LOWORD(l)) {
        case NIN_SELECT:
        case NIN_KEYSELECT: chosen_row = MENU_OPEN; break;
        case WM_CONTEXTMENU: show_menu(window, GET_X_LPARAM(w), GET_Y_LPARAM(w)); break;
        }
        return 0;
    case WM_TIMER:
        if (w == TIMER_TRIM) KillTimer(window, TIMER_TRIM), SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
        return 0;
    case WM_QUERYENDSESSION: return TRUE;
    case WM_ENDSESSION:
        // Windows waits for the other windows, and so for the loop to end as it does for Quit.
        if (w) chosen_row = MENU_QUIT, ReplyMessage(0);
        return 0;
    case WM_CLOSE: chosen_row = MENU_QUIT; return 0;
    }
    return DefWindowProcW(window, message, w, l);
}

static HWND host_window(void) {
    static HWND window;
    if (window) return window;
    WNDCLASSEXW kind = { .cbSize = sizeof kind, .lpfnWndProc = host_hears, .hInstance = GetModuleHandleW(NULL), .lpszClassName = HOST_CLASS };
    RegisterClassExW(&kind);
    taskbar_made = RegisterWindowMessageW(L"TaskbarCreated");
    // Not one for messages alone: those don't hear of a new taskbar or the end of the session.
    window = CreateWindowExW(WS_EX_TOOLWINDOW, HOST_CLASS, L"", WS_POPUP, 0, 0, 0, 0, NULL, NULL, kind.hInstance, NULL);
    if (window) ChangeWindowMessageFilterEx(window, taskbar_made, MSGFLT_ALLOW, NULL);
    return window;
}

// --- Opening at login

// Whether the program that a line of the registry starts is there.
static bool starts_something(const wchar_t *line) {
    int n = 0;
    wchar_t **words = *line ? CommandLineToArgvW(line, &n) : NULL;
    bool there = words && n > 0 && is_there(words[0]);
    LocalFree(words);
    return there;
}

// 0 no, 1 yes, 2 when the user turned it off in Task Manager or Settings.
uint64_t bloodcast_login_item(void) {
    static wchar_t line[32768];
    DWORD size = sizeof line;
    if (RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, L"Bloodcast", RRF_RT_REG_SZ, NULL, line, &size) || !starts_something(line)) return 0;
    uint8_t allowed[32];
    size = sizeof allowed;
    bool off = !RegGetValueW(HKEY_CURRENT_USER, RUN_ALLOWED_KEY, L"Bloodcast", RRF_RT_REG_BINARY, NULL, allowed, &size) && size && allowed[0] & 1;
    return off ? 2 : 1;
}

uint64_t bloodcast_set_login_item(uint64_t on) {
    if (!on) RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"Bloodcast");
    else {
        size_t cap = wcslen(own_path()) + 32;
        wchar_t *line = calloc(cap, sizeof *line);
        if (!line) abort();
        swprintf(line, cap, L"\"%ls\" --autostart", own_path());
        RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"Bloodcast", REG_SZ, line, (DWORD)((wcslen(line) + 1) * sizeof *line));
        free(line);
    }
    // What was turned off there before is asked for again here.
    RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_ALLOWED_KEY, L"Bloodcast");
    return bloodcast_login_item();
}

// --- Small things

// What two file names have in common when the disk takes one for the other: it ignores case, and dots and spaces at the end.
uint64_t bloodcast_name_key(const uint8_t *name, size_t len, uint8_t *out, size_t cap) {
    wchar_t *wide = bc_wide(name, len);
    if (!wide || !*wide) return free(wide), 0;
    int n = (int)wcslen(wide);
    while (n > 1 && (wide[n - 1] == L'.' || wide[n - 1] == L' ')) n--;
    wchar_t *upper = calloc((size_t)n + 1, sizeof *upper);
    uint64_t size = 0;
    if (upper && LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, wide, n, upper, n, NULL, NULL, 0)) {
        size_t bytes;
        char *text = bc_utf8(upper, &bytes);
        size = bytes <= cap ? bc_give(text, bytes, out, cap) : 0;
        free(text);
    }
    free(upper), free(wide);
    return size;
}

static BOOL CALLBACK is_settings(HWND window, LPARAM out) {
    wchar_t kind[64], own[64];
    DWORD process = 0;
    HWND palette = bc_palette();
    GetWindowThreadProcessId(window, &process);
    if (process != GetCurrentProcessId() || !palette || window == palette) return TRUE;
    // The palette and the settings are of the same kind, and no other window of ours is.
    if (!GetClassNameW(window, kind, ARRAYSIZE(kind)) || !GetClassNameW(palette, own, ARRAYSIZE(own)) || wcscmp(kind, own)) return TRUE;
    *(HWND *)out = window;
    return FALSE;
}

// Blood's windows have none. Only the settings show one, in their title and in the taskbar.
static void give_icon(HWND window) {
    if (SendMessageW(window, WM_GETICON, ICON_BIG, 0)) return;
    UINT dpi = GetDpiForWindow(window);
    SendMessageW(window, WM_SETICON, ICON_BIG, (LPARAM)own_icon(GetSystemMetricsForDpi(SM_CXICON, dpi)));
    SendMessageW(window, WM_SETICON, ICON_SMALL, (LPARAM)own_icon(GetSystemMetricsForDpi(SM_CXSMICON, dpi)));
}

static UINT pointed_dpi(HMONITOR *on) {
    POINT at = {};
    GetCursorPos(&at);
    *on = MonitorFromPoint(at, MONITOR_DEFAULTTOPRIMARY);
    UINT x = 0, y = 0;
    return GetDpiForMonitor(*on, MDT_EFFECTIVE_DPI, &x, &y) == S_OK && x ? x : GetDpiForSystem();
}

// Pixels for each point, in the palette's window or the one of the settings. Before there is one it is that of the
// display where it is going to be.
float bloodcast_scale(uint64_t settings) {
    HWND window = NULL;
    HMONITOR on;
    if (settings) EnumWindows(is_settings, (LPARAM)&window);
    if (window) give_icon(window); else window = bc_palette();
    UINT dpi = window ? GetDpiForWindow(window) : pointed_dpi(&on);
    return (float)(dpi ? dpi : USER_DEFAULT_SCREEN_DPI) / USER_DEFAULT_SCREEN_DPI;
}

uint64_t bloodcast_less_motion(void) {
    BOOL moves = TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &moves, 0) && !moves;
}

uint64_t bloodcast_more_contrast(void) {
    HIGHCONTRASTW how = { .cbSize = sizeof how };
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof how, &how, 0) && how.dwFlags & HCF_HIGHCONTRASTON;
}

// Who says it: the palette's window, as Windows takes no word from the provider it makes for a window itself.
static HRESULT STDMETHODCALLTYPE teller_query(IRawElementProviderSimple *me, REFIID id, void **out) {
    bool ok = IsEqualIID(id, &IID_IUnknown) || IsEqualIID(id, &IID_IRawElementProviderSimple);
    return *out = ok ? me : NULL, ok ? S_OK : E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE teller_count(IRawElementProviderSimple *me) { return 1; }
static HRESULT STDMETHODCALLTYPE teller_options(IRawElementProviderSimple *me, enum ProviderOptions *out) { return *out = ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading, S_OK; }
static HRESULT STDMETHODCALLTYPE teller_pattern(IRawElementProviderSimple *me, PATTERNID id, IUnknown **out) { return *out = NULL, S_OK; }
static HRESULT STDMETHODCALLTYPE teller_property(IRawElementProviderSimple *me, PROPERTYID id, VARIANT *out) { return out->vt = VT_EMPTY, S_OK; }
static HRESULT STDMETHODCALLTYPE teller_host(IRawElementProviderSimple *me, IRawElementProviderSimple **out) { return UiaHostProviderFromHwnd(bc_palette(), out); }
static IRawElementProviderSimpleVtbl teller_does = { teller_query, teller_count, teller_count, teller_options, teller_pattern, teller_property, teller_host };
static IRawElementProviderSimple teller = { &teller_does };

// Has the screen reader say `text`, once it is done with what the user typed.
void bloodcast_announce(const uint8_t *bytes, size_t len) {
    if (!bc_palette() || !UiaClientsAreListening()) return;
    wchar_t *text = bc_wide(bytes, len);
    BSTR said = text ? SysAllocString(text) : NULL, about = SysAllocString(L"Bloodcast");
    if (said && about) UiaRaiseNotificationEvent(&teller, NotificationKind_Other, NotificationProcessing_MostRecent, said, about);
    SysFreeString(said), SysFreeString(about);
    free(text);
}

// Goes to the desktop, as a click on another app does, for the self-check.
void bloodcast_leave(void) {
    HWND desktop = GetShellWindow();
    if (desktop) SetForegroundWindow(desktop);
}

// Whether `path` is `folder` or lies in it. Both are whole.
static bool is_in(const wchar_t *path, const wchar_t *folder) {
    size_t n = wcslen(folder);
    while (n && folder[n - 1] == L'\\') n--;
    return n > 2 && wcslen(path) >= n && CompareStringOrdinal(path, (int)n, folder, (int)n, TRUE) == CSTR_EQUAL && (!path[n] || path[n] == L'\\');
}

typedef struct { DWORD process; uint32_t asked; } Ending;

static BOOL CALLBACK close_window(HWND window, LPARAM of) {
    Ending *what = (Ending *)of;
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (process == what->process && IsWindowVisible(window) && !GetWindow(window, GW_OWNER) && PostMessageW(window, WM_CLOSE, 0, 0)) what->asked++;
    return TRUE;
}

// Asks all that runs from the program at `path`, or from that folder, to quit. Returns how many were asked: one without a
// window can't be.
uint64_t bloodcast_quit_there(const uint8_t *bytes, size_t len) {
    enum { LONGEST = 32768 };
    wchar_t *asked = bc_wide_path(bytes, len), *path = calloc(LONGEST, sizeof *path), *running = calloc(LONGEST, sizeof *running);
    uint64_t n = 0;
    HANDLE all = INVALID_HANDLE_VALUE;
    if (asked && path && running && len && GetFullPathNameW(asked, LONGEST, path, NULL) && is_there(path)) all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W one = { .dwSize = sizeof one };
    for (BOOL more = all != INVALID_HANDLE_VALUE && Process32FirstW(all, &one); more; more = Process32NextW(all, &one)) {
        HANDLE process = one.th32ProcessID == GetCurrentProcessId() ? NULL : OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, one.th32ProcessID);
        DWORD size = LONGEST;
        if (process && QueryFullProcessImageNameW(process, 0, running, &size) && is_in(running, path)) {
            Ending what = { .process = one.th32ProcessID };
            EnumWindows(close_window, (LPARAM)&what);
            n += what.asked > 0;
        }
        if (process) CloseHandle(process);
    }
    if (all != INVALID_HANDLE_VALUE) CloseHandle(all);
    free(asked), free(path), free(running);
    return n;
}

// --- The keyboard layout, which the search may have changed. `bloodcast_focus_input` tells of that with `bc_layout_switched`.

typedef struct { int64_t at; uint64_t before, chosen; } LeftLayout;
static HKL layout_before, layout_chosen;
// Later than this, in seconds, the user has settled on a layout themselves.
enum { LEFT_FOR = 3600 };

static int64_t now_seconds(void) {
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    return (int64_t)(((uint64_t)t.dwHighDateTime << 32 | t.dwLowDateTime) / 10000000);
}

void bc_layout_switched(HKL before, HKL chosen) {
    if (!layout_before) layout_before = before;
    layout_chosen = chosen;
    // For a start after a crash.
    LeftLayout left = { now_seconds(), (uintptr_t)layout_before, (uintptr_t)chosen };
    if (layout_before != chosen) RegSetKeyValueW(HKEY_CURRENT_USER, OWN_KEY, L"LayoutToRestore", REG_BINARY, &left, sizeof left);
}

void bloodcast_restore_input(void) {
    if (!layout_before) return;
    // A layout that the user chose since stays.
    if (layout_chosen != layout_before && GetKeyboardLayout(0) == layout_chosen) ActivateKeyboardLayout(layout_before, 0);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, OWN_KEY, L"LayoutToRestore");
    layout_before = layout_chosen = NULL;
}

// Gives the layout back that a Bloodcast which crashed left behind: where all windows have the same one it stays after it.
void bloodcast_recover_input(void) {
    LeftLayout left;
    DWORD size = sizeof left;
    LSTATUS got = RegGetValueW(HKEY_CURRENT_USER, OWN_KEY, L"LayoutToRestore", RRF_RT_REG_BINARY, NULL, &left, &size);
    if (got == ERROR_FILE_NOT_FOUND) return;
    RegDeleteKeyValueW(HKEY_CURRENT_USER, OWN_KEY, L"LayoutToRestore");
    int64_t age = now_seconds() - left.at;
    if (got || size != sizeof left || age < 0 || age > LEFT_FOR) return;
    HKL before = (HKL)(uintptr_t)left.before, chosen = (HKL)(uintptr_t)left.chosen, have[64];
    bool known = false;
    for (int i = GetKeyboardLayoutList(ARRAYSIZE(have), have); i > 0; i--) known |= have[i - 1] == before;
    if (!known) return;
    HWND front = GetForegroundWindow();
    if (front && GetKeyboardLayout(GetWindowThreadProcessId(front, NULL)) == chosen) PostMessageW(front, WM_INPUTLANGCHANGEREQUEST, 0, (LPARAM)before);
    if (GetKeyboardLayout(0) == chosen) ActivateKeyboardLayout(before, 0);
}

// --- What it says on the screen: a few words near the bottom, or a text as large as it fits

static HWND said_window;
static bool said_large;
static ULONGLONG said_at;
// How long the palette may take to go, and to give the keyboard to the app before it.
enum { SETTLES_MS = 700 };

static void hush(void) {
    HWND window = said_window;
    said_window = NULL;
    if (window) DestroyWindow(window);
}

static LRESULT CALLBACK said_hears(HWND window, UINT message, WPARAM w, LPARAM l) {
    bool current = window == said_window;
    switch (message) {
    case WM_NCHITTEST: return said_large ? HTCLIENT : HTTRANSPARENT;
    case WM_SETCURSOR: SetCursor(LoadCursorW(NULL, IDC_ARROW)); return TRUE;
    case WM_TIMER:
    case WM_CLOSE:
        if (current) hush();
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
        if (current && said_large) hush();
        return 0;
    case WM_LARGE:
        if (current) ShowWindow(window, SW_SHOW), SetForegroundWindow(window);
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(w) != WA_INACTIVE || !current || !said_large) break;
        PostMessageW(window, GetTickCount64() - said_at < SETTLES_MS ? WM_LARGE : WM_CLOSE, 0, 0);
        return 0;
    }
    return DefWindowProcW(window, message, w, l);
}

static HFONT font_of(int height, int weight) {
    return CreateFontW(-height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}

// The size that `text` takes in this font, in lines of `across` at most. Wider than that when a word is.
static SIZE size_in(HDC on, const wchar_t *text, int height, int weight, int across, UINT how) {
    HFONT font = font_of(height, weight);
    HGDIOBJ old = SelectObject(on, font);
    RECT r = { 0, 0, across, 0 };
    DrawTextW(on, text, -1, &r, how | DT_CALCRECT);
    SelectObject(on, old);
    DeleteObject(font);
    return (SIZE){ r.right, r.bottom };
}

// How much of a pixel lies within the rounded box, from 0 to 1.
static float inside(float x, float y, float w, float h, float r) {
    float dx = x < r ? r - x : x > w - r ? x - (w - r) : 0, dy = y < r ? r - y : y > h - r ? y - (h - r) : 0;
    float cover = r - sqrtf(dx * dx + dy * dy) + 0.5f;
    return cover < 0 ? 0 : cover > 1 ? 1 : cover;
}


static void say_as(const char *bytes, uint32_t ms, bool large) {
    hush();
    wchar_t *text = bc_wide(bytes, strlen(bytes));
    HMONITOR monitor;
    float scale = (float)pointed_dpi(&monitor) / USER_DEFAULT_SCREEN_DPI;
    MONITORINFO about = { .cbSize = sizeof about };
    HDC screen = GetDC(NULL), on = CreateCompatibleDC(screen);
    static bool known;
    if (!known) {
        WNDCLASSEXW kind = { .cbSize = sizeof kind, .lpfnWndProc = said_hears, .hInstance = GetModuleHandleW(NULL), .lpszClassName = SAID_CLASS };
        known = RegisterClassExW(&kind) != 0;
    }
    if (!text || !*text || !on || !GetMonitorInfoW(monitor, &about)) goto out;
    int room_w = about.rcWork.right - about.rcWork.left, room_h = about.rcWork.bottom - about.rcWork.top;
    UINT how = DT_CENTER | DT_NOPREFIX | DT_WORDBREAK | (words_right ? DT_RTLREADING : 0);
    int weight = large ? FW_SEMIBOLD : FW_MEDIUM, height = (int)(14 * scale), side = (int)((large ? 40 : 18) * scale), above = (int)((large ? 24 : 10) * scale);
    int across = min(large ? room_w * 86 / 100 : (int)(480 * scale), room_w - side * 2), down = large ? room_h * 80 / 100 : room_h / 2;
    if (large) {
        int fits = (int)(12 * scale), too_much = down;
        while (too_much - fits > 1) {
            int middle = (fits + too_much) / 2;
            SIZE s = size_in(on, text, middle, weight, across, how);
            if (s.cx <= across && s.cy <= down) fits = middle; else too_much = middle;
        }
        height = fits;
    }
    SIZE words = size_in(on, text, height, weight, across, how);
    if (words.cx > across) {
        // A word that is too long is broken anywhere.
        how |= DT_EDITCONTROL;
        words = size_in(on, text, height, weight, across, how);
        words.cx = across;
    }
    words.cy = min(words.cy, down);
    int w = words.cx + side * 2, h = words.cy + above * 2;
    BITMAPINFO form = { .bmiHeader = { sizeof form.bmiHeader, w, -h, 1, 32, BI_RGB } };
    uint32_t *px = NULL;
    HBITMAP bitmap = CreateDIBSection(on, &form, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    if (!bitmap) goto out;
    HFONT font = font_of(height, weight);
    HGDIOBJ old = SelectObject(on, bitmap), old_font = SelectObject(on, font);
    SetTextColor(on, RGB(255, 255, 255));
    SetBkMode(on, TRANSPARENT);
    RECT r = { side, above, w - side, h - above };
    DrawTextW(on, text, -1, &r, how);
    GdiFlush();
    // White on black says how much of each pixel the letters cover. The box goes under them.
    float corner = min((float)h / 2, (large ? 28 : 20) * scale);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        uint32_t *p = &px[y * w + x];
        float ink = (float)(*p >> 8 & 255) / 255, box = inside((float)x + 0.5f, (float)y + 0.5f, (float)w, (float)h, corner);
        uint32_t a = (uint32_t)((ink + (1 - ink) * 0.92f) * box * 255 + 0.5f), c = (uint32_t)((ink + (1 - ink) * 0.92f * 0.07f) * box * 255 + 0.5f);
        *p = a << 24 | c << 16 | c << 8 | c;
    }
    POINT at = { about.rcWork.left + (room_w - w) / 2, large ? about.rcWork.top + (room_h - h) / 2 : about.rcWork.bottom - h - (int)(80 * scale) }, from = {};
    SIZE size = { w, h };
    BLENDFUNCTION over = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    said_large = large;
    said_at = GetTickCount64();
    said_window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | (large ? 0 : WS_EX_NOACTIVATE | WS_EX_TRANSPARENT), SAID_CLASS, text, WS_POPUP, at.x, at.y, w, h, NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (said_window) {
        UpdateLayeredWindow(said_window, screen, &at, &size, on, &from, 0, &over, ULW_ALPHA);
        if (ms) SetTimer(said_window, TIMER_SAID, ms, NULL);
        // The search closes first, and gives the keyboard back.
        if (large) PostMessageW(said_window, WM_LARGE, 0, 0);
        else ShowWindow(said_window, SW_SHOWNOACTIVATE);
    }
    SelectObject(on, old_font), SelectObject(on, old);
    DeleteObject(font), DeleteObject(bitmap);
out:
    if (on) DeleteDC(on);
    ReleaseDC(NULL, screen);
    free(text);
}

// Says `text` for a moment, while the palette is hidden.
void bloodcast_tell(const uint8_t *bytes, size_t len) {
    char *text = text_of(bytes, len);
    say_as(text, (uint32_t)told_ms(len, 2500), false);
    free(text);
}

// A timer is up: the same for longer, with a sound.
void bloodcast_ring(const uint8_t *bytes, size_t len) {
    char *text = text_of(bytes, len);
    say_as(text, 10000, false);
    free(text);
    wchar_t sound[MAX_PATH + 32];
    UINT n = GetWindowsDirectoryW(sound, MAX_PATH);
    if (n && n < MAX_PATH) wcscat(sound, L"\\Media\\Alarm01.wav");
    if (!n || n >= MAX_PATH || !is_there(sound) || !PlaySoundW(sound, NULL, SND_FILENAME | SND_ASYNC | SND_NODEFAULT)) PlaySoundW(L"SystemExclamation", NULL, SND_ALIAS | SND_ASYNC);
}

// Shows `text` as large as it fits on the display with the pointer, until a key, a click or another window.
void bloodcast_show_large(const uint8_t *bytes, size_t len) {
    while (len && isspace(bytes[len - 1])) len--;
    while (len && isspace(*bytes)) bytes++, len--;
    if (len > 8000) for (len = 8000; len && (bytes[len] & 0xC0) == 0x80;) len--;
    char *text = text_of(bytes, len);
    say_as(text, 0, true);
    free(text);
}

// The palette is about to be shown, which tells the same.
void bloodcast_arrive(void) { hush(); }
