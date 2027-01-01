// Shortcuts, layouts, the app in front and pasting on Windows, with another process of this program for the other app. It needs
// a desktop to itself for some seconds, as it takes the keyboard:
// clang -std=gnu23 -DUNICODE -D_UNICODE -DCOBJMACROS -Wno-unused-parameter tests/native/hotkeys_windows.c native/windows/host.c -o hotkeys_windows.exe
//   -luser32 -lshell32 -lole32 -luuid -ladvapi32 -ldwmapi -lshlwapi -lversion
#include "../../native/windows/hotkeys.c"

static int failed;
static char said[64];
static int told;

void bloodcast_tell(const uint8_t *text, size_t len) { told++, snprintf(said, sizeof said, "%.*s", (int)len, (const char *)text); }
uint64_t bloodcast_window_powers(void) { return 5; }

static void check(bool ok, const char *what) {
    printf("%s hotkeys: %s\n", ok ? "ok  " : "FAIL", what);
    fflush(stdout);
    failed += !ok;
}

static void turn(DWORD ms) {
    for (ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end;) {
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) TranslateMessage(&m), DispatchMessageW(&m);
        MsgWaitForMultipleObjects(0, NULL, FALSE, 5, QS_ALLINPUT);
    }
}

// --- The other app: a window with a field. It does what it is told by messages.

enum { COME = WM_APP + 1, TAKE_KEY, COPY, LAYOUT, MENUS };
static HWND field;
static int menus_opened;

static LRESULT CALLBACK other(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_SETFOCUS: SetFocus(field); return 0;
        case WM_ENTERMENULOOP: menus_opened++; break;
        case MENUS: return menus_opened;
        case COME:
            if (!SetForegroundWindow(w)) press_nothing(), SetForegroundWindow(w);
            return GetForegroundWindow() == w;
        case TAKE_KEY: return RegisterHotKey(w, 1, MOD_CONTROL | MOD_ALT | MOD_SHIFT, VK_F9);
        case LAYOUT:
            if (lp) ActivateKeyboardLayout((HKL)lp, 0);
            return (LRESULT)GetKeyboardLayout(0);
        case COPY: {
            static const wchar_t text[] = L"pasted";
            HGLOBAL room = GlobalAlloc(GMEM_MOVEABLE, sizeof text);
            memcpy(GlobalLock(room), text, sizeof text);
            GlobalUnlock(room);
            return OpenClipboard(w) && EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, room) && CloseClipboard();
        }
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

static int be_other(void) {
    WNDCLASSW kind = { .lpfnWndProc = other, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"Other App" };
    RegisterClassW(&kind);
    HMENU menu = CreateMenu();
    AppendMenuW(menu, MF_STRING, 1, L"&File");
    HWND w = CreateWindowExW(0, kind.lpszClassName, L"Other App", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 60, 400, 200, NULL, menu, kind.hInstance, NULL);
    field = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE, 0, 0, 380, 30, w, NULL, kind.hInstance, NULL);
    SetFocus(field);
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) TranslateMessage(&m), DispatchMessageW(&m);
    return 0;
}

// --- A program that is replaced while it runs

static int be_replaced(void) {
    wchar_t here[MAX_PATH], aside[MAX_PATH];
    GetModuleFileNameW(NULL, here, MAX_PATH);
    swprintf(aside, MAX_PATH, L"%ls.old", here);
    if (bloodcast_replaced()) return 1;
    if (!MoveFileW(here, aside) || bloodcast_replaced()) return 2;
    if (!CopyFileW(aside, here, TRUE) || !bloodcast_replaced()) return 3;
    return bloodcast_replaced() ? 4 : 0;
}

static HANDLE start(const wchar_t *program, const wchar_t *as) {
    wchar_t line[1024];
    swprintf(line, ARRAYSIZE(line), L"\"%ls\" %ls", program, as);
    STARTUPINFOW how = { .cb = sizeof how };
    PROCESS_INFORMATION is;
    if (!CreateProcessW(program, line, NULL, NULL, FALSE, 0, NULL, NULL, &how, &is)) return NULL;
    CloseHandle(is.hThread);
    return is.hProcess;
}

static void chord(const WORD *all, int count, int up_from) {
    INPUT in[16];
    int n = 0;
    for (int i = 0; i < count; i++) in[n++] = key_of(all[i], false);
    for (int i = count; i-- > up_from;) in[n++] = key_of(all[i], true);
    SendInput((UINT)n, in, sizeof *in);
}

static int heard_by_palette;
static LRESULT CALLBACK own(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_HOTKEY) heard_by_palette = (int)wp;
    return DefWindowProcW(w, m, wp, lp);
}

static char *field_text(HWND edit) {
    static char out[256];
    wchar_t text[128] = L"";
    SendMessageW(edit, WM_GETTEXT, ARRAYSIZE(text), (LPARAM)text);
    snprintf(out, sizeof out, "%ls", text);
    return out;
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "other")) return be_other();
    if (argc > 1 && !strcmp(argv[1], "replaced")) return be_replaced();
    wchar_t self[MAX_PATH], copy[MAX_PATH], old[MAX_PATH];
    uint8_t out[32000];
    GetModuleFileNameW(NULL, self, MAX_PATH);
    char stem[300], lines[320], file[320];
    snprintf(stem, sizeof stem, "%ls", PathFindFileNameW(self));
    snprintf(file, sizeof file, "\n%s\n", stem);
    *strrchr(stem, '.') = 0;
    const size_t first_line = (size_t)snprintf(lines, sizeof lines, "%s\n", stem);

    check(bloodcast_key_code('V', 1, 77) == 9 && bloodcast_key_code('0', 0, 77) == 29 && bloodcast_key_code(0x416, 0, 77) == 77, "a letter has its number");
    HKL english = LoadKeyboardLayoutW(L"00000409", KLF_NOTELLSHELL), russian = LoadKeyboardLayoutW(L"00000419", KLF_NOTELLSHELL), french = LoadKeyboardLayoutW(L"0000040C", KLF_NOTELLSHELL);
    HKL first = GetKeyboardLayout(0);
    ActivateKeyboardLayout(english, 0);
    check(bloodcast_typed_with_cmd(0x2F) == 'v' && bloodcast_typed_with_cmd(0x33) == ',', "Ctrl and a key on an American layout");
    ActivateKeyboardLayout(russian, 0);
    check(bloodcast_typed_with_cmd(0x2F) == 'v' && bloodcast_typed_with_cmd(0x33) == ',', "and on a Russian one");
    ActivateKeyboardLayout(french, 0);
    check(bloodcast_typed_with_cmd(0x10) == 'a' && bloodcast_typed_with_cmd(0x02) == '1', "and on a French one");
    ActivateKeyboardLayout(english, 0);

    uint64_t n = bloodcast_input_sources(out, sizeof out);
    printf("%.*s", (int)n, (char *)out);
    out[n] = 0;
    check(strstr((char *)out, "04190419\tRussian") && strstr((char *)out, "04090409\tEnglish") && bloodcast_input_sources(NULL, 0) == n, "the layouts are listed");

    // The other app, in front
    HANDLE process = start(self, L"other");
    HWND w = NULL, edit = NULL;
    for (int i = 0; i < 200 && !edit; i++) Sleep(20), w = FindWindowW(L"Other App", NULL), edit = w ? FindWindowExW(w, NULL, L"EDIT", NULL) : NULL;
    check(edit && SendMessageW(w, COME, 0, 0), "another app is in front");
    if (!edit) return 1;
    turn(100);

    // Shortcuts. 103 is F11.
    const uint64_t all = HOTKEY_CTRL | HOTKEY_ALT | HOTKEY_SHIFT;
    const WORD f11[] = { VK_LCONTROL, VK_LMENU, VK_LSHIFT, VK_F11 }, alt_space[] = { VK_LMENU, VK_SPACE };
    check(bloodcast_watch_key(7, 103, all) == 1 && !bloodcast_shortcut_kept(103, all), "a shortcut is ours");
    chord(f11, 4, 0);
    turn(200);
    check(bloodcast_pressed_key() == 7 && bloodcast_pressed_key() == 0, "it is heard once");
    bloodcast_drop_keys();
    chord(f11, 4, 0);
    turn(200);
    check(bloodcast_pressed_key() == 0, "after it was given back it is not");
    check(bc_hotkey_pressed(5) && !bc_hotkey_pressed(6) && bloodcast_pressed_key() == 5 && bloodcast_pressed_key() == 0, "a click in the taskbar counts as one");
    check(SendMessageW(w, TAKE_KEY, 0, 0) && bloodcast_shortcut_kept(101, all) == 1 && bloodcast_watch_key(8, 101, all) == 0, "what another app has is told");
    check(bloodcast_shortcut_taken(48, HOTKEY_ALT) && bloodcast_shortcut_taken(118, HOTKEY_ALT) && bloodcast_shortcut_taken(37, HOTKEY_WIN) && !bloodcast_shortcut_taken(49, HOTKEY_ALT) && !bloodcast_shortcut_taken(40, HOTKEY_CTRL | HOTKEY_SHIFT), "what Windows needs is told");
    check(bloodcast_watch_key(1, 49, HOTKEY_ALT) == 1, "Alt+Space can be had");
    chord(alt_space, 2, 1);
    turn(50);
    INPUT alt[] = { key_of(VK_LMENU, true) };
    SendInput(1, alt, sizeof *alt);
    turn(300);
    GUITHREADINFO gui = { .cbSize = sizeof gui };
    GetGUIThreadInfo(GetWindowThreadProcessId(w, NULL), &gui);
    check(bloodcast_pressed_key() == 1 && !SendMessageW(w, MENUS, 0, 0) && !(gui.flags & GUI_INMENUMODE), "it opens no menu in the app in front");
    for (uint64_t i = 1; i <= 32; i++) if (!bloodcast_watch_key(100 + i, i < 27 ? bloodcast_key_code('a' + i - 1, 0, 0) : bloodcast_key_code('0' + i - 27, 0, 0), all)) check(false, "room for 32 shortcuts");
    check(wanted_count == 33, "there is room for 32 more");
    bloodcast_drop_keys();

    // Which app it is
    n = bloodcast_front_app(1, out, sizeof out);
    out[n] = 0;
    check(!strcmp((char *)out, stem) && bloodcast_target() == (int64_t)(uintptr_t)w && !bloodcast_target_covered(), "the app in front has a name and is the one to paste into");
    check(bloodcast_paste_rights() == 2 && bloodcast_can_paste() && bloodcast_target_stays(), "it can be pasted into");
    check(SendMessageW(w, COPY, 0, 0), "something is copied in it");
    n = bloodcast_copied_in(out, sizeof out);
    out[n] = 0;
    check(!strncmp((char *)out, lines, first_line) && strstr((char *)out, file), "the copy is known to be from it");
    n = bloodcast_copied_in(out, first_line + 1);
    check(n == first_line && !memcmp(out, lines, first_line), "only whole lines are written where there is little room");

    bloodcast_ask_around();
    ULONGLONG since = GetTickCount64();
    while (!(n = bloodcast_around(NULL, 0)) && GetTickCount64() - since < 8000) turn(10);
    uint64_t got = bloodcast_around(out, sizeof out);
    out[got] = 0;
    char *path = bc_utf8_path(self, NULL);
    printf("after %llu ms:\n%s", GetTickCount64() - since, (char *)out);
    check(n && got == n && !strncmp((char *)out, "1\t5\n", 4) && strstr((char *)out, path) && !bloodcast_around(out, sizeof out), "it is among the apps that run");

    // The palette over it
    WNDCLASSW kind = { .lpfnWndProc = own, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"Palette" };
    RegisterClassW(&kind);
    HWND palette = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kind.lpszClassName, L"Bloodcast", WS_POPUP, 100, 100, 300, 200, NULL, NULL, kind.hInstance, NULL);
    check((HKL)SendMessageW(w, LAYOUT, 0, (LPARAM)english) == english, "an American layout is in use");
    bloodcast_prepare_input((const uint8_t *)"04190419", 8);
    ShowWindow(palette, SW_SHOW);
    bloodcast_focus_input();
    turn(100);
    check(GetForegroundWindow() == palette && bloodcast_keys_went() == 0, "the palette gets the keyboard");
    check(GetKeyboardLayout(0) == russian, "and the layout that is set");
    check(bloodcast_target_stays() && bloodcast_target() == (int64_t)(uintptr_t)w, "the app from before is remembered");
    chord((WORD[]){ VK_LCONTROL }, 1, 1);
    turn(100);
    check(bloodcast_holds_command() == 1, "Ctrl alone is held");
    chord((WORD[]){ VK_LSHIFT }, 1, 1);
    turn(100);
    check(bloodcast_holds_command() == 0, "Ctrl and Shift are something else");
    INPUT up[] = { key_of(VK_LSHIFT, true), key_of(VK_LCONTROL, true) };
    SendInput(2, up, sizeof *up);
    turn(100);
    check(bloodcast_holds_command() == 0, "it is let go");
    check(bloodcast_watch_key(3, 103, all) == 1, "a shortcut while there is a palette");
    chord(f11, 4, 0);
    turn(200);
    check(heard_by_palette == 3, "comes in as an event of it");
    bloodcast_drop_keys();
    check(bloodcast_front_app(0, out, sizeof out) == 0, "Bloodcast itself is no app in front");

    // Away, and pasting, while Alt is still held from a shortcut
    SendMessageW(edit, WM_SETTEXT, 0, (LPARAM)L"");
    chord((WORD[]){ VK_LMENU }, 1, 1);
    ShowWindow(palette, SW_HIDE);
    bloodcast_paste(2, (const uint8_t *)"sorry", 5);
    check(bc_pasting() == 1, "a paste is under way");
    turn(1500);
    SendInput(1, alt, sizeof *alt);
    check(bc_pasting() == 0 && !told && !strcmp(field_text(edit), "pasted"), "it arrives");
    chord((WORD[]){ 'X' }, 1, 0);
    turn(200);
    printf("     %s\n", field_text(edit));
    check(strlen(field_text(edit)) == 7 && !strncmp(field_text(edit), "past", 4) && !strcmp(field_text(edit) + 5, "ed"), "the cursor went back into it");
    check(GetKeyboardLayout(0) == english && (HKL)SendMessageW(w, LAYOUT, 0, 0) == english, "the layout from before is back");
    check(bloodcast_keys_went() == 2, "the keyboard is in another app");

    // The same when it is given back before the palette goes
    bloodcast_prepare_input((const uint8_t *)"04190419", 8);
    ShowWindow(palette, SW_SHOW);
    bloodcast_focus_input();
    turn(100);
    check(GetKeyboardLayout(0) == russian, "the layout is set once more");
    bc_restore_input();
    ShowWindow(palette, SW_HIDE);
    turn(300);
    check(GetKeyboardLayout(0) == english && (HKL)SendMessageW(w, LAYOUT, 0, 0) == english, "and is back once more");

    bloodcast_prepare_input((const uint8_t *)"latin", 5);
    ActivateKeyboardLayout(russian, 0);
    choose_layout();
    check(is_latin(GetKeyboardLayout(0)) && !is_latin(russian), "a layout with Latin letters is found");
    previous_layout = english, bc_restore_input();
    ActivateKeyboardLayout(english, 0);

    // The app goes away meanwhile
    bloodcast_paste(0, (const uint8_t *)"sorry", 5);
    SendMessageW(w, WM_CLOSE, 0, 0);
    turn(1500);
    check(told == 1 && !strcmp(said, "sorry") && !bc_pasting(), "a paste into an app that is gone is given up");
    check(bloodcast_target() == 0 && !bloodcast_can_paste(), "nothing is pasted into then");
    TerminateProcess(process, 0);

    GetTempPathW(MAX_PATH, copy);
    wcscat_s(copy, MAX_PATH, L"bloodcast replaced.exe");
    swprintf(old, MAX_PATH, L"%ls.old", copy);
    CopyFileW(self, copy, FALSE);
    process = start(copy, L"replaced");
    DWORD code = 99;
    WaitForSingleObject(process, 10000);
    GetExitCodeProcess(process, &code);
    printf("     %lu\n", code);
    check(code == 0, "another version in place of this one is noticed once");
    Sleep(200);
    DeleteFileW(copy), DeleteFileW(old);
    ActivateKeyboardLayout(first, 0);
    return failed ? 1 : 0;
}
