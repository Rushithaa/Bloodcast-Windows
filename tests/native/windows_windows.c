// Windows of other programs, their apps, processes and menus. The other program is a copy of this one, so that nothing else is touched: what
// closes the windows of all apps is tried on a desktop of its own, where there are no others. Build and run it on Windows from the repository:
//   clang -std=gnu23 -DUNICODE -D_UNICODE -DCOBJMACROS -DNOMINMAX tests/native/windows_windows.c -o build/windows_test.exe && build/windows_test.exe
#define _CRT_SECURE_NO_WARNINGS
#include "../../native/windows/windows.c"
#include "../../native/windows/host.c"
#pragma comment(lib, "user32")
#pragma comment(lib, "shell32")
#pragma comment(lib, "ole32")
#pragma comment(lib, "oleaut32")
#pragma comment(lib, "uuid")
#pragma comment(lib, "advapi32")
#pragma comment(lib, "dwmapi")
#pragma comment(lib, "shlwapi")
#pragma comment(lib, "propsys")
#pragma comment(lib, "version")
#pragma comment(lib, "iphlpapi")
#pragma comment(lib, "ws2_32")
#pragma comment(lib, "psapi")

static int64_t g_target;
static char g_sorry[256];
int64_t bloodcast_target(void) { return g_target; }
void bloodcast_tell(const uint8_t *text, size_t len) { snprintf(g_sorry, sizeof g_sorry, "%.*s", (int)len, (const char *)text); }

static int failed;
static void check(bool ok, const char *what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    fflush(stdout);
    failed += !ok;
}

// --- The other program. It says in its title what was chosen in its menus.

static LRESULT CALLBACK on_app(HWND w, UINT what, WPARAM wp, LPARAM lp) {
    if (what == WM_COMMAND) {
        wchar_t said[64];
        swprintf(said, 64, L"chosen %d", LOWORD(wp));
        SetWindowTextW(w, said);
        return 0;
    }
    // The grey comes only as the menu opens.
    if (what == WM_INITMENUPOPUP) { EnableMenuItem((HMENU)wp, 103, MF_BYCOMMAND | MF_GRAYED); return 0; }
    if (what == WM_CLOSE && GetPropW(w, L"Stays")) return 0;
    if (what == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(w, what, wp, lp);
}

static int be_app(bool seen) {
    // The console that it gets when it is opened again would be a window of it too.
    FreeConsole();
    WSADATA wsa;
    struct sockaddr_in at = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    WSAStartup(MAKEWORD(2, 2), &wsa);
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    bind(s, (void *)&at, sizeof at);
    listen(s, 1);
    if (!seen) { Sleep(60000); return 0; }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW is = {.lpfnWndProc = on_app, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"BloodcastTestApp", .hCursor = LoadCursorW(NULL, IDC_ARROW)};
    RegisterClassW(&is);
    HMENU bar = CreateMenu(), file = CreatePopupMenu(), more = CreatePopupMenu();
    AppendMenuW(file, MF_STRING, 101, L"&Open\u2026\tCtrl+Shift+O");
    AppendMenuW(file, MF_SEPARATOR, 0, NULL);
    AppendMenuW(file, MF_STRING | MF_CHECKED, 102, L"Fish && &Chips\tAlt+F4");
    AppendMenuW(file, MF_STRING, 103, L"Never");
    AppendMenuW(more, MF_STRING, 104, L"Zoom &In\tCtrl++");
    AppendMenuW(file, MF_POPUP, (UINT_PTR)more, L"&More");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)file, L"&File");
    HWND w = CreateWindowExW(0, is.lpszClassName, L"Bloodcast test app", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 120, 130, 500, 300, NULL, bar, is.hInstance, NULL);
    if (!w) return 1;
    for (MSG m; GetMessageW(&m, NULL, 0, 0) > 0;) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}

// --- Helpers

static wchar_t g_app[MAX_PATH];
static char *g_path;
#define PATH (const uint8_t *)g_path, strlen(g_path)

static void pump(void) { for (MSG m; PeekMessageW(&m, NULL, 0, 0, PM_REMOVE);) DispatchMessageW(&m); }

static HANDLE start(const wchar_t *how, DWORD *pid) {
    wchar_t line[MAX_PATH + 32], desktop[64] = L"";
    swprintf(line, MAX_PATH + 32, L"\"%ls\" %ls", g_app, how);
    GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof desktop, NULL);
    STARTUPINFOW with = {.cb = sizeof with, .lpDesktop = desktop};
    PROCESS_INFORMATION is = {};
    if (!CreateProcessW(NULL, line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &with, &is)) { printf("FAIL cannot start the app\n"); exit(1); }
    CloseHandle(is.hThread);
    if (pid) *pid = is.dwProcessId;
    return is.hProcess;
}

typedef struct { DWORD pid; HWND window; size_t count; } Find;
static BOOL CALLBACK find(HWND w, LPARAM data) {
    Find *f = (Find *)data;
    if (is_class(w, L"BloodcastTestApp") && IsWindowVisible(w) && (!f->pid || process_of(w) == f->pid)) { f->window = w; f->count++; }
    return TRUE;
}
static HWND window_of(DWORD pid) {
    Find f = {.pid = pid};
    for (int i = 0; i < 150 && !f.window; i++) { EnumWindows(find, (LPARAM)&f); if (!f.window) Sleep(20); }
    if (f.window) heard(f.window);
    return f.window;
}
static size_t windows_left(void) { Find f = {}; EnumWindows(find, (LPARAM)&f); return f.count; }

static bool ends(HANDLE process) { bool over = WaitForSingleObject(process, 5000) == WAIT_OBJECT_0; CloseHandle(process); return over; }

static char g_text[1 << 20];
static const char *wait_for(uint64_t (*found)(uint8_t *, size_t), int ms) {
    *g_text = 0;
    for (int i = 0; i < ms / 10; i++) {
        pump();
        uint64_t n = found((uint8_t *)g_text, sizeof g_text - 1);
        if (n) { g_text[n] = 0; return g_text; }
        Sleep(10);
    }
    return g_text;
}
static const char *ask(uint64_t what, HWND w, int x, int y, int wide, int high) {
    bloodcast_window_ask(what, (uint64_t)(uintptr_t)w, x, y, wide, high);
    return wait_for(bloodcast_window_told, 5000);
}
static bool title_is(HWND w, const wchar_t *want) {
    wchar_t is[128] = L"";
    for (int i = 0; i < 100; i++) { pump(); GetWindowTextW(w, is, 128); if (!wcscmp(is, want)) return true; Sleep(20); }
    return false;
}

// --- What is checked

static void check_window(void) {
    DWORD pid;
    HANDLE app = start(L"", &pid);
    HWND w = window_of(pid);
    g_target = (int64_t)(intptr_t)w;
    check(bloodcast_window_powers() == 123, "window_powers");
    unsigned long long id = 0;
    int x, y, wide, high, fixed, full, rx, ry, rw = 0, rh = 0;
    int n = sscanf(ask(FRONT, NULL, (int)g_target, 0, 0, 0), "done\n%llu\t%d\t%d\t%d\t%d\t%d\t%d\n%d\t%d\t%d\t%d", &id, &x, &y, &wide, &high, &fixed, &full, &rx, &ry, &rw, &rh);
    check(n == 11 && id == (uintptr_t)w && !fixed && !full && rw > 0 && rh > 0, "window_ask tells the window in front and the display");
    bloodcast_window_ask(FRONT, 0, pid, 0, 0, 0);
    check(sscanf(wait_for(bloodcast_window_told, 3000), "done\n%llu", &id) == 1 && id == (uintptr_t)w, "the target can be a process too");
    check(!strcmp(ask(MOVE, w, rx, ry, 640, 420), "done\n0\t0\t640\t420") || (rx || ry), "a move ends exactly where it should");
    RECT r = frame_of(w);
    check(r.left == rx && r.top == ry && r.right - r.left == 640 && r.bottom - r.top == 420, "the frame is the one that is seen");
    check(!strcmp(ask(MAXIMIZE, w, 0, 0, 0, 0), "done") && IsZoomed(w), "maximize");
    check(!strncmp(ask(MOVE, w, rx + 50, ry + 60, 600, 400), "done\n", 5) && !IsZoomed(w) && (r = frame_of(w)).left == rx + 50 && r.right == rx + 650, "a maximized window can be moved");
    check(!strcmp(ask(FULL, w, 0, 0, 0, 0), "refused"), "full screen is refused by a window that has none");
    check(!strcmp(ask(MINIMIZE, w, 0, 0, 0, 0), "done") && IsIconic(w), "minimize");
    check(!strcmp(ask(RAISE, w, 0, 0, 0, 0), "done") && becomes(w, IsIconic, false), "raise brings a minimized window back");
    for (int i = 0; i < 50 && !is_in_front(w); i++) Sleep(20);
    check(is_in_front(w), "and in front");
    check(!strcmp(ask(MOVE, (HWND)(uintptr_t)1, 0, 0, 9, 9), "refused"), "a window that nobody was told of is refused");
    bloodcast_window_ask(FRONT, 0, g_target, 0, 0, 0);
    bloodcast_window_drop();
    check(!*wait_for(bloodcast_window_told, 300), "window_drop");

    bloodcast_windows_ask();
    char want[512];
    snprintf(want, sizeof want, "\n%llu\t0\t%s\t", (unsigned long long)(uintptr_t)w, g_path);
    check(strstr(wait_for(bloodcast_windows_found, 20000), want) && strstr(g_text, "\tBloodcast test app\n"), "windows_found lists the window");
    check(!bloodcast_windows_found(NULL, 0), "and only once");
    bloodcast_windows_ask();
    bloodcast_windows_forget();
    check(!*wait_for(bloodcast_windows_found, 500), "windows_forget");

    check(bloodcast_hide_app(PATH) == 1 && becomes(w, IsIconic, true), "hide_app");
    check(bloodcast_hide_app(PATH) == 0, "hide_app finds none on screen");
    to_front(w);
    SetPropW(w, L"Stays", (HANDLE)1);
    check(bloodcast_quit_app(PATH) == 1 && WaitForSingleObject(app, 1200) == WAIT_TIMEOUT, "quit_app lets the app stay when it asks something");
    RemovePropW(w, L"Stays");
    check(bloodcast_quit_app(PATH) == 1 && ends(app), "quit_app");
    check(bloodcast_quit_app(PATH) == 0, "quit_app knows when it does not run");
}

static void check_menus(void) {
    DWORD pid;
    HANDLE app = start(L"", &pid);
    HWND w = window_of(pid);
    g_target = (int64_t)(intptr_t)w;
    check(bloodcast_menus_read() == 1, "menus_read");
    static char all[65536];
    *all = 0;
    for (int i = 0; i < 20 && !strstr(all, "done\n") && !strstr(all, "silent"); i++) strcat(all, wait_for(bloodcast_menus_found, 1000));
    unsigned long long open = 0, grey = 0, deep = 0;
    char *at = strstr(all, "\tFile\tOpen\xe2\x80\xa6\t79\t0\t0\t1\t0\n");
    for (char *c = at; c && c > all && c[-1] != '\n'; c--) at = c - 1;
    if (at) open = strtoull(at, NULL, 10);
    check(open > 0, "menus_found has an item with its keys");
    check(strstr(all, "\tFile\tFish & Chips\t63239\t0\t0\t10\t1\n") != NULL, "one with a tick");
    check(strstr(all, "\tFile \xe2\x80\xba More\tZoom In\t43\t0\t0\t0\t0\n") != NULL, "one in a menu inside another");
    check(strstr(all, "\tFile\tNever\t0\t0\t0\t0\t0\n") != NULL, "and one without keys");
    if (!open || !strstr(all, "Never")) printf("%s\n", all);
    grey = open + 2;
    deep = open + 3;
    const char *sorry = "It is grey";
    check(bloodcast_menus_choose(open, (const uint8_t *)sorry, strlen(sorry)) == 1 && title_is(w, L"chosen 101"), "menus_choose");
    check(bloodcast_menus_choose(deep, (const uint8_t *)sorry, strlen(sorry)) == 1 && title_is(w, L"chosen 104"), "menus_choose in a menu inside another");
    check(!*g_sorry && bloodcast_menus_choose(grey, (const uint8_t *)sorry, strlen(sorry)) == 1, "a grey item is known");
    for (int i = 0; i < 100 && !*g_sorry; i++) { pump(); Sleep(20); }
    check(!strcmp(g_sorry, sorry) && title_is(w, L"chosen 104"), "but not chosen, and that is said");
    bloodcast_menus_drop();
    check(!bloodcast_menus_choose(open, (const uint8_t *)sorry, strlen(sorry)), "menus_drop");
    TerminateProcess(app, 0);
    ends(app);
}

static void check_processes(void) {
    DWORD pid, mute;
    HANDLE app = start(L"", &pid), quiet = start(L"mute", &mute);
    HWND w = window_of(pid);
    Sleep(500);
    uint64_t n = bloodcast_processes((uint8_t *)g_text, sizeof g_text - 1);
    g_text[n] = 0;
    char want[64];
    snprintf(want, sizeof want, "%lu\t%lu\t", pid, GetCurrentProcessId());
    char *line = strstr(g_text, want), path[512] = "";
    unsigned long long used, bytes = 0;
    unsigned port = 0;
    check(line && sscanf(line + strlen(want), "%llu\t%llu\t%511[^\t\n]\t%u", &used, &bytes, path, &port) == 4, "processes has the app, its parent and its port");
    check(!strcmp(path, g_path) && bytes > 65536 && port > 1023, "with its path and its memory");
    n = bloodcast_processes((uint8_t *)g_text, 300);
    check(n <= 300 && (!n || g_text[n - 1] == '\n'), "what does not fit is left out by whole lines");
    check(bloodcast_stop_process(pid, 1, (const uint8_t *)"C:/other.exe", 12) == 0 && IsWindow(w), "stop_process leaves another file alone");
    check(bloodcast_stop_process(4, 1, PATH) == 0, "and the system");
    check(bloodcast_stop_process(pid, 0, PATH) == 3 && ends(app), "stop_process asks a window to close");
    check(bloodcast_quit_app(PATH) == MUST_END, "quit_app cannot ask one without a window");
    check(bloodcast_stop_process(mute, 0, PATH) == 1 && ends(quiet), "stop_process ends one without a window");
    check(bloodcast_stop_process(mute, 0, PATH) == 0, "and knows when it is gone");

    quiet = start(L"mute", &mute);
    check(bloodcast_end_app(0, PATH) == 1 && ends(quiet), "end_app");
    quiet = start(L"mute", &mute);
    check(bloodcast_end_app(1, PATH) == 1 && ends(quiet) && (w = window_of(0)), "end_app opens it again");
    DWORD before = process_of(w);
    app = OpenProcess(SYNCHRONIZE, FALSE, before);
    check(bloodcast_restart_app(PATH) == 1 && ends(app), "restart_app closes the app");
    w = window_of(0);
    check(w && process_of(w) != before, "and opens it again");
    check(bloodcast_quit_app(PATH) == 1, "and it can be quit");
    for (int i = 0; i < 100 && windows_left(); i++) Sleep(20);
}

// On a desktop of its own.
static int check_all(void) {
    DWORD pid[3];
    HANDLE app[3];
    HWND w[3];
    for (int i = 0; i < 3; i++) { app[i] = start(L"", &pid[i]); w[i] = window_of(pid[i]); }
    g_target = (int64_t)(intptr_t)w[0];
    check(bloodcast_all_apps(0) == 2 && becomes(w[1], IsIconic, true) && becomes(w[2], IsIconic, true) && !IsIconic(w[0]), "all_apps hides the others");
    check(bloodcast_all_apps(1) == 2 && becomes(w[1], IsIconic, false) && becomes(w[2], IsIconic, false), "all_apps shows them again");
    check(bloodcast_all_apps(2) == 2 && ends(app[1]) && ends(app[2]) && IsWindow(w[0]), "all_apps quits the others");
    check(bloodcast_all_apps(3) == 1 && ends(app[0]), "all_apps quits all");
    check(bloodcast_all_apps(3) == 0, "all_apps knows when there are none");
    return failed;
}

int wmain(int argc, wchar_t **argv) {
    wchar_t own[MAX_PATH], line[MAX_PATH + 32];
    GetModuleFileNameW(NULL, own, MAX_PATH);
    if (wcsstr(own, L"bloodcast_testapp")) return be_app(argc < 2);
    GetTempPathW(MAX_PATH, line);
    GetLongPathNameW(line, g_app, MAX_PATH);
    wcscat(g_app, L"bloodcast_testapp.exe");
    g_path = bc_utf8_path(g_app, NULL);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (argc > 1) return check_all();
    if (!CopyFileW(own, g_app, FALSE)) { printf("FAIL cannot copy the app\n"); return 1; }
    check_window();
    check_menus();
    check_processes();
    HDESK apart = CreateDesktopW(L"BloodcastTest", NULL, NULL, 0, GENERIC_ALL, NULL);
    swprintf(line, MAX_PATH + 32, L"\"%ls\" all", own);
    STARTUPINFOW with = {.cb = sizeof with, .lpDesktop = L"BloodcastTest"};
    PROCESS_INFORMATION is;
    DWORD code = 1;
    if (apart && CreateProcessW(NULL, line, NULL, NULL, TRUE, 0, NULL, NULL, &with, &is)) {
        if (WaitForSingleObject(is.hProcess, 60000) == WAIT_OBJECT_0) GetExitCodeProcess(is.hProcess, &code);
    }
    failed += (int)code;
    Sleep(200);
    DeleteFileW(g_app);
    printf("%d failed\n", failed);
    return failed ? 1 : 0;
}
