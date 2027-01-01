// Checks native/windows/app.c and say.c: one Bloodcast at a time, its icon and menu, opening at login, a new start in its place, and
// what it says on the screen. It needs a desktop, and no Bloodcast that runs.
//   clang -std=gnu23 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -DUNICODE -D_UNICODE -DCOBJMACROS -DNOMINMAX tests/native/app_windows.c native/windows/app.c native/windows/say.c native/windows/host.c -o build/app_windows.exe -luser32 -lgdi32 -lshell32 -lole32 -loleaut32 -luuid -ladvapi32 -lshcore -luiautomationcore -lwinmm
#define _CRT_SECURE_NO_WARNINGS
#include "../../native/windows/host.h"
#include <shellapi.h>
#include <shobjidl.h>
#include <stdio.h>
#include <uiautomation.h>

void bloodcast_turn(void), bloodcast_offscreen_turn(void), bloodcast_rest(uint64_t), bloodcast_start(void), bloodcast_leave(void), bloodcast_hurry(void), bloodcast_begin(void), bloodcast_restore_input(void), bloodcast_recover_input(void), bloodcast_arrive(void);
uint64_t bloodcast_busy(void), bloodcast_renewed(void), bloodcast_reopened(void), bloodcast_hand_over(void), bloodcast_opened_at_login(void), bloodcast_reader(void), bloodcast_login_item(void), bloodcast_menu_choice(void), bloodcast_less_motion(void), bloodcast_more_contrast(void);
uint64_t bloodcast_renew(const uint8_t *, size_t), bloodcast_carried(uint8_t *, size_t), bloodcast_version(uint8_t *, size_t), bloodcast_wanted(uint8_t *, size_t), bloodcast_tongues(uint8_t *, size_t);
uint64_t bloodcast_set_login_item(uint64_t), bloodcast_menu_icon(uint64_t), bloodcast_quit_there(const uint8_t *, size_t), bloodcast_name_key(const uint8_t *, size_t, uint8_t *, size_t);
uint64_t bloodcast_set_menus(const uint8_t *, size_t, const uint8_t *, size_t, const uint8_t *, size_t);
void bloodcast_tell(const uint8_t *, size_t), bloodcast_ring(const uint8_t *, size_t), bloodcast_show_large(const uint8_t *, size_t), bloodcast_announce(const uint8_t *, size_t);
void bloodcast_words(const uint8_t *, size_t, uint64_t, const uint8_t *, size_t);
float bloodcast_scale(uint64_t);
const char *bloodcast_translated(const char *, size_t *);

#define TEXT_OF(s) (const uint8_t *)(s), strlen(s)
#define RUN L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define ALLOWED L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run"

static int failed;
static void check(const char *what, bool ok) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    fflush(stdout);
    failed += !ok;
}

// The parts of clipboard.c and hotkeys.c that app.c asks.
static bool under_way;
static uint64_t pressed;
static char unpacked[16];
uint64_t bc_clipboard_pack(uint8_t *out, size_t cap) { return bc_give("extra", 5, out, cap); }
void bc_clipboard_unpack(const uint8_t *bytes, size_t len) { memcpy(unpacked, bytes, min(len, sizeof unpacked - 1)); }
bool bc_under_way(void) { return under_way; }
bool bc_hotkey_pressed(uint64_t id) { return pressed = id, true; }

static void pump(DWORD ms) {
    for (ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end;) {
        bloodcast_offscreen_turn();
        MsgWaitForMultipleObjectsEx(0, NULL, 10, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}

static wchar_t self[MAX_PATH];
static HANDLE start_as(const wchar_t *exe, const wchar_t *part, const wchar_t *words) {
    wchar_t line[1024];
    swprintf(line, 1024, L"\"%ls\" %ls", exe, words);
    SetEnvironmentVariableW(L"APP_TEST", part);
    STARTUPINFOW how = { .cb = sizeof how };
    PROCESS_INFORMATION made = {};
    bool ok = CreateProcessW(exe, line, NULL, NULL, FALSE, 0, NULL, NULL, &how, &made);
    SetEnvironmentVariableW(L"APP_TEST", NULL);
    if (!ok) return NULL;
    CloseHandle(made.hThread);
    return made.hProcess;
}

// What the other process ended with, while this one goes on hearing messages. -1 when it did not end.
static int end_of(HANDLE process) {
    DWORD code = (DWORD)-1;
    for (ULONGLONG end = GetTickCount64() + 15000; process && GetTickCount64() < end;) {
        if (MsgWaitForMultipleObjectsEx(1, &process, 50, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_OBJECT_0) { GetExitCodeProcess(process, &code); break; }
        bloodcast_offscreen_turn();
    }
    if (process) CloseHandle(process);
    return (int)code;
}
static int other(const wchar_t *part, const wchar_t *words) { return end_of(start_as(self, part, words)); }

static bool wanted_is(const char *what) {
    uint8_t text[256];
    uint64_t n = bloodcast_wanted(text, sizeof text);
    return n == strlen(what) && !memcmp(text, what, n);
}

static HWND said(void) {
    HWND window = FindWindowW(L"BloodcastSaid", NULL);
    return window && IsWindowVisible(window) ? window : NULL;
}

// What the palette of Blood has for a screen reader, without which Windows passes nothing on.
static HRESULT STDMETHODCALLTYPE shown_query(IRawElementProviderSimple *me, REFIID id, void **out) {
    bool ok = IsEqualIID(id, &IID_IUnknown) || IsEqualIID(id, &IID_IRawElementProviderSimple);
    return *out = ok ? me : NULL, ok ? S_OK : E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE shown_count(IRawElementProviderSimple *me) { return 1; }
static HRESULT STDMETHODCALLTYPE shown_options(IRawElementProviderSimple *me, enum ProviderOptions *out) { return *out = ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading, S_OK; }
static HRESULT STDMETHODCALLTYPE shown_pattern(IRawElementProviderSimple *me, PATTERNID id, IUnknown **out) { return *out = NULL, S_OK; }
static HRESULT STDMETHODCALLTYPE shown_property(IRawElementProviderSimple *me, PROPERTYID id, VARIANT *out) { return out->vt = VT_EMPTY, S_OK; }
static HRESULT STDMETHODCALLTYPE shown_host(IRawElementProviderSimple *me, IRawElementProviderSimple **out) { return UiaHostProviderFromHwnd(FindWindowW(L"AppTest", L"Bloodcast"), out); }
static IRawElementProviderSimpleVtbl shown_does = { shown_query, shown_count, shown_count, shown_options, shown_pattern, shown_property, shown_host };
static IRawElementProviderSimple shown = { &shown_does };

static LRESULT CALLBACK plain(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_DESTROY && GetEnvironmentVariableW(L"APP_TEST", NULL, 0)) PostQuitMessage(7);
    if (message == WM_GETOBJECT && (LONG)l == UiaRootObjectId && FindWindowW(L"AppTest", L"Bloodcast") == window) return UiaReturnRawElementProvider(window, w, l, &shown);
    if (message == WM_HOTKEY) pressed = w;
    return DefWindowProcW(window, message, w, l);
}
static HWND make_window(const wchar_t *title) {
    WNDCLASSW kind = { .lpfnWndProc = plain, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"AppTest" };
    RegisterClassW(&kind);
    return CreateWindowExW(0, kind.lpszClassName, title, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 300, 200, NULL, NULL, kind.hInstance, NULL);
}

// As if the user had clicked it: Windows lets only the app with the keyboard give it on, or one that hears a key.
static bool to_front(HWND window) {
    // Alt by itself would open the menu of the window.
    INPUT keys[] = { { .type = INPUT_KEYBOARD, .ki = { .wVk = VK_MENU } }, { .type = INPUT_KEYBOARD, .ki = { .wVk = VK_F24 } }, { .type = INPUT_KEYBOARD, .ki = { .wVk = VK_F24, .dwFlags = KEYEVENTF_KEYUP } }, { .type = INPUT_KEYBOARD, .ki = { .wVk = VK_MENU, .dwFlags = KEYEVENTF_KEYUP } } };
    SendInput(2, keys, sizeof *keys);
    SetForegroundWindow(window);
    SendInput(2, keys + 2, sizeof *keys);
    pump(100);
    return GetForegroundWindow() == window;
}

// --- A screen reader

static HANDLE heard;
static HRESULT STDMETHODCALLTYPE query(IUIAutomationNotificationEventHandler *me, REFIID id, void **out) {
    bool ok = IsEqualIID(id, &IID_IUnknown) || IsEqualIID(id, &IID_IUIAutomationNotificationEventHandler);
    return *out = ok ? me : NULL, ok ? S_OK : E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE one_more(IUIAutomationNotificationEventHandler *me) { return 1; }
static HRESULT STDMETHODCALLTYPE hear(IUIAutomationNotificationEventHandler *me, IUIAutomationElement *from, enum NotificationKind kind, enum NotificationProcessing how, BSTR text, BSTR about) {
    if (text && !wcscmp(text, L"3 r\u00e9sultats")) SetEvent(heard);
    return S_OK;
}
static IUIAutomationNotificationEventHandlerVtbl hearing = { query, one_more, one_more, hear };
static IUIAutomationNotificationEventHandler reader = { &hearing };

static int listen_to(HWND window) {
    heard = CreateEventW(NULL, TRUE, FALSE, NULL);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IUIAutomation5 *all = NULL;
    IUIAutomationElement *at = NULL;
    if (FAILED(CoCreateInstance(&CLSID_CUIAutomation8, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation5, (void **)&all))) return 1;
    if (FAILED(IUIAutomation5_ElementFromHandle(all, window, &at))) return 2;
    if (FAILED(IUIAutomation5_AddNotificationEventHandler(all, at, TreeScope_Subtree, NULL, &reader))) return 3;
    SetWindowTextW(FindWindowW(L"AppTest", L"ears"), L"ears open");
    DWORD got = WaitForSingleObject(heard, 8000);
    IUIAutomation5_RemoveAllEventHandlers(all);
    return got == WAIT_OBJECT_0 ? 0 : 4;
}

// --- What the other processes do

static int act(const wchar_t *part) {
    if (!wcscmp(part, L"reader")) return bloodcast_begin(), bloodcast_reader() ? 10 : 11;
    if (!wcscmp(part, L"hand over")) return bloodcast_begin(), bloodcast_hand_over() ? 10 : 11;
    if (!wcscmp(part, L"at login")) return bloodcast_opened_at_login() ? 10 : 11;
    if (!wcscmp(part, L"listen")) return listen_to(FindWindowW(L"AppTest", L"Bloodcast"));
    if (!wcscmp(part, L"window")) {
        make_window(L"to be closed");
        MSG m;
        while (GetMessageW(&m, NULL, 0, 0) > 0) DispatchMessageW(&m);
        return 7;
    }
    if (!wcscmp(part, L"crash")) {
        bc_layout_switched(LoadKeyboardLayoutW(L"00000409", 0), LoadKeyboardLayoutW(L"00000407", 0));
        TerminateProcess(GetCurrentProcess(), 9);
    }
    if (!wcscmp(part, L"renew")) {
        // The new one is this function again, in the process that `bloodcast_renew` makes.
        uint64_t how = bloodcast_renewed();
        if (!how) {
            if (bloodcast_hand_over()) return 20;
            bloodcast_start();
            bloodcast_renew(TEXT_OF("kept\ttext"));
            return 21;
        }
        uint8_t text[64];
        bool same = how == 1 && bloodcast_carried(NULL, 0) == 9 && bloodcast_carried(text, sizeof text) == 9 && !memcmp(text, "kept\ttext", 9) && !strcmp(unpacked, "extra") && !bloodcast_carried(text, sizeof text);
        Sleep(300);
        // The lock has come along.
        bool alone = same && !bloodcast_hand_over();
        HANDLE done = OpenEventW(EVENT_MODIFY_STATE, FALSE, alone ? L"Local\\AppTestGood" : L"Local\\AppTestBad");
        if (done) SetEvent(done);
        for (int i = 0; i < 1000 && bloodcast_menu_choice() != 6; i++) pump(10);
        return 0;
    }
    return 99;
}

// --- The checks

static void check_one(void) {
    check("a word with no Bloodcast that runs is not told", other(L"reader", L"open emoji") == 11);
    check("the version is said", other(L"reader", L"--version") == 10);
    check("a word it does not know ends it", other(L"reader", L"nonsense") == 10);
    check("the first one is alone", !bloodcast_hand_over());
    bloodcast_start();
    check("nothing is asked for at first", wanted_is("") && !bloodcast_reopened() && !bloodcast_menu_choice());
    check("a second one leaves", other(L"hand over", L"") == 10 && bloodcast_reopened() && !bloodcast_reopened());
    check("one at login shows nothing", other(L"hand over", L"--autostart") == 10 && !bloodcast_reopened());
    check("open", other(L"reader", L"open emoji caf\u00e9") == 10 && wanted_is("emoji caf\xC3\xA9") && wanted_is(""));
    check("search", other(L"reader", L"search two words") == 10 && wanted_is("search two words"));
    check("a link", other(L"reader", L"bloodcast://open?x=1") == 10 && wanted_is("bloodcast://open?x=1"));
    check("too little room keeps it", other(L"reader", L"settings") == 10 && bloodcast_wanted(NULL, 0) == 8 && wanted_is("settings"));
    check("toggle while it rests", other(L"reader", L"toggle") == 10 && pressed == 1);
    check("press", other(L"reader", L"press 12") == 10 && pressed == 12);
    check("opened at login", other(L"at login", L"--autostart") == 10 && other(L"at login", L"") == 11 && !bloodcast_opened_at_login());
}

static DWORD WINAPI use_menu(void *out) {
    wchar_t *all = out;
    HWND menu = NULL;
    for (int i = 0; i < 200 && !menu; i++) Sleep(20), menu = FindWindowW(L"#32768", NULL);
    HMENU rows = menu ? (HMENU)SendMessageW(menu, MN_GETHMENU, 0, 0) : NULL;
    for (int i = 0; i < GetMenuItemCount(rows); i++) {
        wchar_t one[100] = L"-";
        GetMenuStringW(rows, (UINT)i, one, 100, MF_BYPOSITION);
        wcscat(wcscat(all, *one ? one : L"-"), L"|");
    }
    HWND host = FindWindowW(L"BloodcastHost", NULL);
    for (int i = 0; i < 2; i++) PostMessageW(host, WM_KEYDOWN, VK_DOWN, 0);
    PostMessageW(host, WM_KEYDOWN, VK_RETURN, 0);
    return 0;
}

static void check_tray(void) {
    HWND host = FindWindowW(L"BloodcastHost", NULL);
    NOTIFYICONIDENTIFIER icon = { .cbSize = sizeof icon, .hWnd = host, .uID = 1 };
    RECT at;
    const char *rows = "1\t32\t4\tOpen & show\n\n4\t44\t1\tSettings\n6\t0\t0\tQuit\n";
    check("the icon comes", bloodcast_menu_icon(1) == 1 && Shell_NotifyIconGetRect(&icon, &at) == S_OK);
    check("the icon dims", bloodcast_menu_icon(2) == 1 && Shell_NotifyIconGetRect(&icon, &at) == S_OK);
    check("the menu is taken", bloodcast_set_menus((const uint8_t *)"", 0, (const uint8_t *)"", 0, TEXT_OF(rows)) == 1);
    PostMessageW(host, WM_APP + 1, 0, MAKELPARAM(NIN_SELECT, 1));
    pump(50);
    check("a click on the icon opens", bloodcast_menu_choice() == 1 && !bloodcast_menu_choice());
    static wchar_t seen[400];
    HANDLE user = CreateThread(NULL, 0, use_menu, seen, 0, NULL);
    PostMessageW(host, WM_APP + 1, MAKEWPARAM(300, 300), MAKELPARAM(WM_CONTEXTMENU, 1));
    pump(50);
    WaitForSingleObject(user, 5000);
    check("the menu has its rows", !wcscmp(seen, L"Open && show\tAlt+Space|-|Settings\tWin+,|Quit|"));
    check("a row of the menu is chosen", bloodcast_menu_choice() == 4);
    SendMessageW(host, RegisterWindowMessageW(L"TaskbarCreated"), 0, 0);
    check("the icon outlives the taskbar", Shell_NotifyIconGetRect(&icon, &at) == S_OK);
    check("the icon goes", bloodcast_menu_icon(0) == 0 && Shell_NotifyIconGetRect(&icon, &at) != S_OK);
    SendMessageW(host, WM_ENDSESSION, FALSE, 0);
    check("a log-out that is called off ends nothing", !bloodcast_menu_choice());
}

static void check_login(void) {
    static wchar_t before[32768], line[32768];
    uint8_t allowed[64];
    DWORD size = sizeof before, allowed_size = sizeof allowed;
    bool had = !RegGetValueW(HKEY_CURRENT_USER, RUN, L"Bloodcast", RRF_RT_REG_SZ, NULL, before, &size);
    bool had_allowed = !RegGetValueW(HKEY_CURRENT_USER, ALLOWED, L"Bloodcast", RRF_RT_REG_BINARY, NULL, allowed, &allowed_size);
    check("opens at login", bloodcast_set_login_item(1) == 1 && bloodcast_login_item() == 1);
    DWORD got = sizeof line;
    wchar_t right[MAX_PATH + 32];
    swprintf(right, ARRAYSIZE(right), L"\"%ls\" --autostart", self);
    check("with this program", !RegGetValueW(HKEY_CURRENT_USER, RUN, L"Bloodcast", RRF_RT_REG_SZ, NULL, line, &got) && !wcscmp(line, right));
    uint8_t off[12] = { 3 };
    RegSetKeyValueW(HKEY_CURRENT_USER, ALLOWED, L"Bloodcast", REG_BINARY, off, sizeof off);
    check("turned off in Task Manager", bloodcast_login_item() == 2);
    check("turned on again", bloodcast_set_login_item(1) == 1);
    check("no longer", bloodcast_set_login_item(0) == 0 && bloodcast_login_item() == 0);
    if (had) RegSetKeyValueW(HKEY_CURRENT_USER, RUN, L"Bloodcast", REG_SZ, before, size);
    if (had_allowed) RegSetKeyValueW(HKEY_CURRENT_USER, ALLOWED, L"Bloodcast", REG_BINARY, allowed, allowed_size);
}

static void check_words(void) {
    static uint8_t text[8192];
    uint64_t n = bloodcast_tongues(text, sizeof text - 1);
    text[n < sizeof text ? n : 0] = 0;
    wchar_t locale[1024] = L"", *rest;
    char *line = strchr((char *)text, '\n');
    bool known = line && MultiByteToWideChar(CP_UTF8, 0, line + 1, -1, locale, ARRAYSIZE(locale)) && wcstok(locale, L" ", &rest) && IsValidLocaleName(locale);
    if (line) *line = 0;
    check("the languages lie beside the program", line && strlen((char *)text) > 10 && !strcmp(line - 10, "/languages") && !strchr((char *)text, '\\'));
    check("Windows names its language", known);
    wchar_t source[MAX_PATH];
    wcscpy(source, self), wcscpy(wcsrchr(source, L'\\') + 1, L"package.blood");
    n = bloodcast_version(text, sizeof text);
    check("the version", n >= 5 && n < 20 && memchr(text, '.', n));
    HANDLE file = CreateFileW(source, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    check("none for one that was built here", file != INVALID_HANDLE_VALUE && !bloodcast_version(text, sizeof text));
    CloseHandle(file);
    size_t len;
    bloodcast_words(TEXT_OF("Quit\tBeenden\n"), 0, TEXT_OF("de"));
    const char *quit = bloodcast_translated("Quit", &len);
    check("its words", len == 7 && !memcmp(quit, "Beenden", 7));
    bloodcast_words((const uint8_t *)"", 0, 0, (const uint8_t *)"", 0);
    uint8_t a[64], b[64];
    uint64_t na = bloodcast_name_key(TEXT_OF("\xC3\x84pfel.TXT. "), a, sizeof a), nb = bloodcast_name_key(TEXT_OF("\xC3\xA4PFEL.txt"), b, sizeof b);
    check("one name for the disk", na && na == nb && !memcmp(a, b, na));
    nb = bloodcast_name_key(TEXT_OF("apfel.txt"), b, sizeof b);
    check("and another", nb && (na != nb || memcmp(a, b, na)));
}

static void check_screen(void) {
    HWND palette = make_window(L"Bloodcast");
    pump(100);
    check("the scale", bloodcast_scale(0) == (float)GetDpiForWindow(palette) / 96 && bloodcast_scale(1) >= 1);
    pressed = 0;
    check("toggle with a palette", other(L"reader", L"toggle") == 10 && (pump(50), pressed == 1));
    other(L"reader", L"show");
    bloodcast_turn();
    check("show with a palette", bloodcast_menu_choice() == 1);

    bloodcast_tell(TEXT_OF("Copied \xE2\x9C\x93"));
    pump(100);
    HWND window = said();
    RECT r;
    check("it says something", window && GetWindowRect(window, &r) && r.right > r.left && GetForegroundWindow() != window);
    bloodcast_arrive();
    check("and no more once the palette is there", !said());
    bloodcast_tell(TEXT_OF("x"));
    pump(2800);
    check("or after a while", !said());
    bloodcast_ring(TEXT_OF("Tea is ready"));
    pump(3000);
    check("a timer stays longer", said());
    bloodcast_arrive();
    check("the palette has the keyboard", to_front(palette));
    bloodcast_show_large(TEXT_OF(" 12345\n"));
    pump(200);
    window = said();
    wchar_t text[32] = L"";
    if (window) GetWindowTextW(window, text, 32);
    check("large text", window && GetWindowRect(window, &r) && r.right - r.left > GetSystemMetrics(SM_CXSCREEN) / 2 && !wcscmp(text, L"12345"));
    check("has the keyboard", window && GetForegroundWindow() == window);
    if (window) PostMessageW(window, WM_KEYDOWN, VK_ESCAPE, 0);
    pump(50);
    check("a key ends it", !said());

    bool front = to_front(palette);
    bloodcast_leave();
    pump(200);
    check("it goes to the desktop", front && GetForegroundWindow() != palette);

    HWND ears = make_window(L"ears");
    HANDLE listens = start_as(self, L"listen", L"");
    for (int i = 0; i < 500 && !FindWindowW(L"AppTest", L"ears open"); i++) pump(20);
    bloodcast_announce(TEXT_OF("3 r\xC3\xA9sultats"));
    int how = end_of(listens);
    if (how) printf("     %d\n", how);
    check("the screen reader says it", how == 0);
    DestroyWindow(ears);
    DestroyWindow(palette);

    BOOL moves = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &moves, 0);
    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (void *)(intptr_t)0, 0);
    bool still = bloodcast_less_motion();
    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (void *)(intptr_t)1, 0);
    check("less motion", still && !bloodcast_less_motion());
    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (void *)(intptr_t)moves, 0);
    printf("     more contrast is %s here\n", bloodcast_more_contrast() ? "on" : "off");
}

static void check_layouts(void) {
    HKL was = GetKeyboardLayout(0), us = LoadKeyboardLayoutW(L"00000409", 0), german = LoadKeyboardLayoutW(L"00000407", 0);
    if (!us || !german || us == german) { check("two keyboard layouts", false); return; }
    ActivateKeyboardLayout(german, 0);
    bc_layout_switched(us, german);
    bloodcast_restore_input();
    check("the layout is given back", GetKeyboardLayout(0) == us);
    bc_layout_switched(german, us);
    ActivateKeyboardLayout(german, 0);
    bloodcast_restore_input();
    check("one that the user chose stays", GetKeyboardLayout(0) == german);
    check("after a crash", other(L"crash", L"") == 9);
    ActivateKeyboardLayout(german, 0);
    bloodcast_recover_input();
    check("the layout is given back too", GetKeyboardLayout(0) == us);
    ActivateKeyboardLayout(german, 0);
    bloodcast_recover_input();
    check("but once", GetKeyboardLayout(0) == german);
    ActivateKeyboardLayout(was, 0);
    if (was != german) UnloadKeyboardLayout(german);
}

static void check_quit_there(void) {
    wchar_t folder[MAX_PATH], exe[MAX_PATH + 40];
    GetTempPathW(MAX_PATH, folder);
    swprintf(exe, ARRAYSIZE(exe), L"%lsapp-test-%lu", folder, GetCurrentProcessId());
    // The short names of old, as in ADMINI~1, are for other programs to have.
    CreateDirectoryW(exe, NULL);
    GetLongPathNameW(exe, folder, MAX_PATH);
    swprintf(exe, ARRAYSIZE(exe), L"%ls\\closes.exe", folder);
    CopyFileW(self, exe, FALSE);
    HANDLE closes = start_as(exe, L"window", L""), stays = start_as(self, L"window", L"");
    WaitForInputIdle(closes, 5000), WaitForInputIdle(stays, 5000);
    pump(500);
    char *path = bc_utf8_path(folder, NULL);
    check("what runs from a folder is asked to quit", bloodcast_quit_there(TEXT_OF(path)) == 1 && end_of(closes) == 7);
    check("and nothing else", WaitForSingleObject(stays, 300) == WAIT_TIMEOUT && bloodcast_quit_there(TEXT_OF(path)) == 0);
    check("none for no folder", bloodcast_quit_there(TEXT_OF("")) == 0 && bloodcast_quit_there(TEXT_OF("C:/")) == 0);
    TerminateProcess(stays, 0);
    CloseHandle(stays);
    free(path);
    DeleteFileW(exe);
    RemoveDirectoryW(folder);
}

static void check_renewing(void) {
    LASTINPUTINFO last = { .cbSize = sizeof last };
    INPUT key = { .type = INPUT_KEYBOARD, .ki = { .wVk = VK_F24 } };
    SendInput(1, &key, sizeof key);
    key.ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(1, &key, sizeof key);
    check("busy while the user types", bloodcast_busy() == 1);
    for (int i = 0; i < 20 && GetLastInputInfo(&last) && GetTickCount() - last.dwTime < 5200; i++) pump(500);
    check("not busy later", bloodcast_busy() == 0);
    under_way = true;
    check("busy with something under way", bloodcast_busy() == 1);
    under_way = false;
    bloodcast_rest(1);
    bloodcast_rest(0);

    HANDLE quits = start_as(self, L"reader", L"quit");
    uint64_t row = 0;
    for (int i = 0; i < 100 && !row; i++) pump(20), row = bloodcast_menu_choice();
    check("quit", row == 6);
    check("one that starts while this ends does not wake it", other(L"hand over", L"") == 10 && !bloodcast_reopened());
    CloseHandle(quits);
}

static void check_renewed(void) {
    HANDLE ends[] = { CreateEventW(NULL, TRUE, FALSE, L"Local\\AppTestGood"), CreateEventW(NULL, TRUE, FALSE, L"Local\\AppTestBad") };
    HANDLE first = start_as(self, L"renew", L"");
    check("a new one takes its place", WaitForMultipleObjects(2, ends, FALSE, 15000) == WAIT_OBJECT_0);
    check("and the old one is gone", end_of(first) == 0);
    check("the new one hears the next", other(L"reader", L"open notes") == 10);
    check("and quits", other(L"reader", L"quit") == 10 && other(L"reader", L"open notes") == 11);
}

int main(void) {
    GetModuleFileNameW(NULL, self, MAX_PATH);
    wchar_t part[32];
    if (GetEnvironmentVariableW(L"APP_TEST", part, 32)) return act(part);
    SetEnvironmentVariableW(L"BLOODCAST_VERIFY_DIR", NULL);
    if (FindWindowW(L"BloodcastHost", NULL)) return puts("Quit Bloodcast first"), 2;
    // First, as this one has the lock later.
    check_renewed();
    bloodcast_begin();
    bloodcast_hurry();
    for (int i = 0; i < 50 && !GetModuleHandleW(L"windowscodecs.dll"); i++) Sleep(100);
    check("what the first window needs is there", GetModuleHandleW(L"d3d12.dll") && GetModuleHandleW(L"windowscodecs.dll"));
    check_one();
    check_tray();
    check_login();
    check_words();
    check_screen();
    check_layouts();
    check_quit_there();
    check_renewing();
    printf("%d failed\n", failed);
    return failed != 0;
}
