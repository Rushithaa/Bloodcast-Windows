// The settings window as Windows has it: its place, the shortcuts typed into it, and the system's file chooser. Windows
// of its own stand for the palette and Settings, and the keys are really pressed, so it needs a desktop.
//   clang -std=c23 -Wall -Wextra tests/native/forms_windows.c native/windows/host.c -o forms_test.exe -luser32 -lole32 -luuid -lshell32
#include "../../native/windows/forms.c"

static int bad;
static void expect(bool ok, const char *what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    bad += !ok;
}

static void pump(DWORD ms) {
    const ULONGLONG until = GetTickCount64() + ms;
    for (ULONGLONG now; (now = GetTickCount64()) < until;) {
        MSG m;
        MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)min(until - now, 10), QS_ALLINPUT);
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) TranslateMessage(&m), DispatchMessageW(&m);
    }
}

// What Blood hears next, or "" after a while.
static const char *next(int ms) {
    static char said[2000];
    uint64_t n = 0;
    for (; !(n = bloodcast_form_event((uint8_t *)said, sizeof said - 1)) && ms > 0; ms -= 10) pump(10);
    said[n] = 0;
    return said;
}

static bool hears(const char *what, int ms) {
    const char *said = next(ms);
    if (!strcmp(said, what)) return true;
    printf("     heard \"%s\" and not \"%s\"\n", said, what);
    return false;
}

static void press(WORD key, bool up) {
    INPUT in = { .type = INPUT_KEYBOARD, .ki = { .wVk = key, .wScan = (WORD)MapVirtualKeyW(key, MAPVK_VK_TO_VSC), .dwFlags = (up ? KEYEVENTF_KEYUP : 0) | (key == VK_LWIN || key == VK_DELETE || (key >= VK_LEFT && key <= VK_DOWN) ? KEYEVENTF_EXTENDEDKEY : 0) } };
    SendInput(1, &in, sizeof in);
    pump(30);
}

static void chord(const WORD *keys) {
    int n = 0;
    while (keys[n]) press(keys[n++], false);
    while (n) press(keys[--n], true);
}
#define PRESS(...) chord((const WORD[]){ __VA_ARGS__, 0 })

// --- The windows

static int keys_seen, chars_seen;
static bool ctrl_seen;
static LRESULT CALLBACK window_proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_KEYDOWN || m == WM_SYSKEYDOWN) keys_seen++, ctrl_seen = GetKeyState(VK_CONTROL) < 0;
    if (m == WM_CHAR) chars_seen = (int)a;
    return DefWindowProcW(w, m, a, b);
}

static HWND make(const wchar_t *title, DWORD style, DWORD ex, int x, int y, int wide, int tall) {
    return CreateWindowExW(ex, L"BloodUiWindowClass", title, style, x, y, wide, tall, NULL, NULL, GetModuleHandleW(NULL), NULL);
}

// Also where another program has just been used.
static void to_front(HWND w) {
    for (int i = 0; i < 10 && GetForegroundWindow() != w; i++) {
        const DWORD other = GetWindowThreadProcessId(GetForegroundWindow(), NULL), own = GetCurrentThreadId();
        AttachThreadInput(own, other, TRUE);
        SetForegroundWindow(w);
        AttachThreadInput(own, other, FALSE);
        pump(50);
    }
}

// --- The chooser

static BOOL CALLBACK is_dialog(HWND w, LPARAM out) {
    wchar_t class[16];
    if (!is_ours(w) || !IsWindowVisible(w) || !GetClassNameW(w, class, 16) || wcscmp(class, L"#32770")) return TRUE;
    *(HWND *)out = w;
    return FALSE;
}

static HWND dialog(bool there) {
    HWND d = NULL;
    for (int i = 0; i < 1000; i++) {
        d = NULL;
        EnumWindows(is_dialog, (LPARAM)&d);
        if (!d == !there) break;
        pump(10);
    }
    if (there) pump(700);
    return d;
}

static BOOL CALLBACK is_edit(HWND w, LPARAM out) {
    wchar_t class[16];
    if (!IsWindowVisible(w) || !GetClassNameW(w, class, 16) || wcscmp(class, L"Edit")) return TRUE;
    const int id = GetDlgCtrlID(w);
    if (id != 1148 && id != 1152) return TRUE;
    *(HWND *)out = w;
    return FALSE;
}

static void answer(const wchar_t *path) {
    HWND d = dialog(true), edit = NULL;
    expect(d != NULL, "the chooser of Windows comes up");
    if (!d) return;
    expect(GetWindow(d, GW_OWNER) == settings() && !IsWindowEnabled(settings()), "it belongs to Settings, which waits for it");
    expect(bloodcast_form_busy() == 1, "Settings is busy meanwhile");
    if (path) {
        EnumChildWindows(d, is_edit, (LPARAM)&edit);
        expect(edit != NULL, "it has a field for the name");
        SendMessageW(edit, WM_SETTEXT, 0, (LPARAM)path);
        pump(200);
    }
    PostMessageW(GetDlgItem(d, path ? IDOK : IDCANCEL), BM_CLICK, 0, 0);
    expect(!dialog(false), "it goes");
    for (int i = 0; i < 300 && bloodcast_form_busy(); i++) pump(10);
    expect(bloodcast_form_busy() == 0, "Settings is not busy afterwards");
}

int main(void) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    setvbuf(stdout, NULL, _IONBF, 0);
    RegisterClassW(&(WNDCLASSW){ .lpfnWndProc = window_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"BloodUiWindowClass" });

    expect(bloodcast_form_middle() == NOWHERE && bloodcast_form_top() == NOWHERE, "without a window it is nowhere");
    expect(bloodcast_form_state() == 0 && bloodcast_form_busy() == 0 && bloodcast_form_room(2) == 0, "and says nothing of itself");
    expect(bloodcast_flow_start() == 0, "without a palette nothing turns into Settings");
    bloodcast_form_open(NULL, 0);

    HWND palette = make(L"Bloodcast", WS_POPUP, WS_EX_TOPMOST | WS_EX_TOOLWINDOW, 200, 100, 600, 300);
    expect(bloodcast_flow_start() == 0, "nor while the palette is hidden");
    expect(bloodcast_form_middle() == NOWHERE, "the palette is not taken for Settings");
    HWND w = make(L"Bloodcast Settings", WS_OVERLAPPEDWINDOW, 0, 5, 5, 500, 400), other = make(L"Another", WS_POPUP, 0, 0, 0, 50, 50);
    const float scale = (float)GetDpiForWindow(w) / 96;

    // --- Its place
    RECT r;
    bloodcast_form_open(NULL, 0);
    GetWindowRect(w, &r);
    expect(r.left == 250 && r.top == 100 && !IsWindowVisible(w), "before it shows it goes to where the palette opens");
    SetWindowPos(palette, NULL, -300, GetSystemMetrics(SM_CYSCREEN) - 60, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    bloodcast_form_open(NULL, 0);
    GetWindowRect(w, &r);
    const RECT room = room_at(w);
    expect(r.left == room.left && r.bottom == room.bottom, "but not over the edges of the display");
    SetWindowPos(w, NULL, 250, 100, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    expect(bloodcast_form_middle() == 500 / scale && bloodcast_form_top() == -100 / scale, "it says where its middle and its top are");
    expect(bloodcast_form_room(0) == room.left / scale && bloodcast_form_room(1) == -room.bottom / scale && bloodcast_form_room(2) == (room.right - room.left) / scale && bloodcast_form_room(3) == (room.bottom - room.top) / scale && bloodcast_form_room(4) == 0, "and which room it has");

    ShowWindow(palette, SW_SHOW);
    expect(bloodcast_flow_start() == 1, "the palette turns into Settings where it can be seen");
    ShowWindow(w, SW_SHOW);
    to_front(palette);
    bloodcast_form_open(NULL, 0);
    ShowWindow(palette, SW_HIDE);
    pump(100);
    expect(GetForegroundWindow() == w && bloodcast_form_state() == 31, "Settings is in front then, with its buttons");
    ShowWindow(w, SW_MINIMIZE);
    pump(300);
    expect(bloodcast_form_busy() == 1 && !(bloodcast_form_state() & 1), "in the taskbar it is busy");
    bloodcast_form_open(NULL, 0);
    pump(300);
    expect(!IsIconic(w) && bloodcast_form_busy() == 0, "and comes back from there");

    expect(bloodcast_flow_state() == 0, "nothing turns by itself");
    bloodcast_flow_back();
    expect(bloodcast_flow_state() == 1 && bloodcast_flow_state() == 0, "going back is told once");
    bloodcast_flow_back(), bloodcast_flow_reset();
    expect(bloodcast_flow_state() == 0, "and not once the palette is there");

    // --- A shortcut
    to_front(w);
    expect(GetForegroundWindow() == w, "the keyboard is in Settings");
    keys_seen = 0;
    PRESS('J');
    expect(keys_seen == 1 && !*next(50), "keys go to the window");
    keys_seen = 0;
    bloodcast_form_record(1);
    PRESS(VK_LCONTROL, VK_LSHIFT, 'K');
    expect(hears("chord\t10 107", 500), "Ctrl+Shift+K is recorded");
    PRESS(VK_LMENU, VK_SPACE);
    expect(hears("chord\t4 32", 500), "Alt+Space is, and opens no menu");
    PRESS(VK_LWIN, 'E');
    expect(hears("chord\t1 101", 500), "Win+E is, before the desktop has it");
    PRESS(VK_LWIN, VK_LMENU, VK_UP);
    expect(hears("chord\t5 63232", 500), "arrows are");
    PRESS(VK_F7);
    expect(hears("chord\t0 63242", 500), "function keys are");
    PRESS(VK_LCONTROL, VK_NUMPAD4);
    expect(hears("chord\t8 63743", 500), "a key that can't be one is told as that");
    PRESS(VK_LCONTROL);
    expect(!*next(100), "Ctrl alone is nothing");
    PRESS(VK_TAB);
    expect(hears("to_alias\t", 500), "Tab goes on to the alias");
    PRESS(VK_BACK);
    expect(hears("clear_keys\t", 500), "Backspace clears");
    PRESS(VK_DELETE);
    expect(hears("clear_keys\t", 500), "and so does Delete");
    PRESS(VK_ESCAPE);
    expect(hears("stop\t", 500), "Esc stops");
    expect(keys_seen == 0, "none of it reached the window");
    pump(300);
    expect(GetForegroundWindow() == w, "nor the desktop");

    press(VK_LCONTROL, false), press('K', false);
    expect(hears("chord\t8 107", 500), "one is recorded");
    bloodcast_form_record(0);
    press('K', false);
    expect(hook && keys_seen == 0, "while it is held, the window hears nothing of it");
    press('K', true), press(VK_LCONTROL, true);
    expect(!hook, "and nothing is caught once it is let go");
    PRESS('J');
    expect(keys_seen == 1 && !*next(50), "keys go to the window again");

    press(VK_RETURN, false);
    bloodcast_form_record(1);
    press(VK_RETURN, false), press(VK_RETURN, true);
    expect(!*next(50), "the key that began it is not recorded");
    ShowWindow(other, SW_SHOW), to_front(other);
    expect(hears("lost\t", 500), "it ends when the keyboard goes elsewhere");
    keys_seen = 0;
    PRESS('J');
    expect(keys_seen == 1 && !*next(50), "where keys are keys");
    bloodcast_form_record(0);
    ShowWindow(other, SW_HIDE);
    to_front(w);

    // --- Keys of the self-check
    keys_seen = chars_seen = 0;
    bloodcast_form_key('k', 40, 0);
    expect(keys_seen == 1 && chars_seen == 'k' && !ctrl_seen, "a letter is typed");
    bloodcast_form_key('3', 20, 1);
    expect(keys_seen == 2 && ctrl_seen && chars_seen == 'k' && GetKeyState(VK_CONTROL) >= 0, "Cmd is Ctrl here");
    bloodcast_form_record(1);
    bloodcast_form_key('k', 40, 12);
    expect(hears("chord\t12 107", 100), "and it can be recorded");
    bloodcast_form_close();
    expect(!recording && !hook, "closing ends that");
    expect(bloodcast_form_press((const uint8_t *)"x", 1) == 0, "there is no button of the system to press");
    expect(!*next(0), "nothing else was told");

    // --- Choosing
    wchar_t temp[MAX_PATH], dir[MAX_PATH + 40], file[MAX_PATH + 80], line[MAX_PATH + 100];
    char few[8];
    GetTempPathW(MAX_PATH, temp);
    GetLongPathNameW(temp, temp, MAX_PATH);
    swprintf(dir, MAX_PATH + 40, L"%lsbloodcast forms \u00e9 %lu", temp, GetCurrentProcessId());
    CreateDirectoryW(dir, NULL);
    swprintf(file, MAX_PATH + 80, L"%ls\\My Export.rayconfig", dir);
    CloseHandle(CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL));

    bloodcast_form_choose_export();
    bloodcast_form_choose_folder(); // one at a time
    answer(file);
    swprintf(line, MAX_PATH + 100, L"import_file\t%ls", file);
    char *want = bc_utf8_path(line, NULL);
    expect(hears(want, 1000), "an export is chosen, with / in its path");
    free(want);

    bloodcast_form_choose_folder();
    answer(dir);
    swprintf(line, MAX_PATH + 100, L"leave_out\t%ls", dir);
    want = bc_utf8_path(line, NULL);
    for (int i = 0; i < 100 && !bloodcast_form_event((uint8_t *)few, sizeof few); i++) pump(10);
    expect(bloodcast_form_event((uint8_t *)few, sizeof few) == strlen(want), "what doesn't fit says how long it is");
    expect(hears(want, 1000), "and is still there: a folder is chosen");
    free(want);

    bloodcast_form_choose_app();
    answer(L"C:\\Windows\\System32\\notepad.exe");
    expect(hears("skipped\tnotepad", 1000), "an app is chosen by its name");

    bloodcast_form_choose_folder();
    answer(NULL);
    expect(!*next(200), "Cancel says nothing");

    bloodcast_form_choose_folder();
    dialog(true);
    DestroyWindow(w);
    bloodcast_form_close();
    expect(!dialog(false), "the chooser goes with Settings");
    expect(!*next(300), "and says nothing either");

    DeleteFileW(file), RemoveDirectoryW(dir);
    DestroyWindow(palette), DestroyWindow(other);
    printf("%d failed\n", bad);
    return bad != 0;
}
