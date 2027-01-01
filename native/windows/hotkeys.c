// Shortcuts that work in every app, the keyboard layouts, which app the user came from, and pasting into it.
#include "hotkeys.h"
#include <appmodel.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
#include <wchar.h>

void bloodcast_tell(const uint8_t *text, size_t len);
uint64_t bloodcast_window_powers(void);

// What goes with a shortcut for every app, as Bloodcast counts it. There Cmd is the Windows key.
enum { HOTKEY_WIN = 1, HOTKEY_SHIFT = 2, HOTKEY_ALT = 4, HOTKEY_CTRL = 8 };

// No keyboard has this key. Pressed while Alt or Win is held, it keeps the app in front from opening its menu, or
// Windows the Start menu, when they are let go.
#define NO_KEY 0xE8

// --- Keys. Bloodcast's settings name them; the numbers are a Mac's.

static const struct { uint8_t code; char types; uint8_t vk; } keys[] = {
    { 0, 'a', 'A' }, { 1, 's', 'S' }, { 2, 'd', 'D' }, { 3, 'f', 'F' }, { 4, 'h', 'H' }, { 5, 'g', 'G' }, { 6, 'z', 'Z' }, { 7, 'x', 'X' }, { 8, 'c', 'C' }, { 9, 'v', 'V' },
    { 11, 'b', 'B' }, { 12, 'q', 'Q' }, { 13, 'w', 'W' }, { 14, 'e', 'E' }, { 15, 'r', 'R' }, { 16, 'y', 'Y' }, { 17, 't', 'T' }, { 18, '1', '1' }, { 19, '2', '2' }, { 20, '3', '3' },
    { 21, '4', '4' }, { 22, '6', '6' }, { 23, '5', '5' }, { 24, '=', VK_OEM_PLUS }, { 25, '9', '9' }, { 26, '7', '7' }, { 27, '-', VK_OEM_MINUS }, { 28, '8', '8' }, { 29, '0', '0' },
    { 30, ']', VK_OEM_6 }, { 31, 'o', 'O' }, { 32, 'u', 'U' }, { 33, '[', VK_OEM_4 }, { 34, 'i', 'I' }, { 35, 'p', 'P' }, { 36, 0, VK_RETURN }, { 37, 'l', 'L' }, { 38, 'j', 'J' },
    { 39, '\'', VK_OEM_7 }, { 40, 'k', 'K' }, { 41, ';', VK_OEM_1 }, { 42, '\\', VK_OEM_5 }, { 43, ',', VK_OEM_COMMA }, { 44, '/', VK_OEM_2 }, { 45, 'n', 'N' }, { 46, 'm', 'M' },
    { 47, '.', VK_OEM_PERIOD }, { 48, 0, VK_TAB }, { 49, ' ', VK_SPACE }, { 50, '`', VK_OEM_3 }, { 51, 0, VK_BACK }, { 53, 0, VK_ESCAPE }, { 64, 0, VK_F17 }, { 79, 0, VK_F18 },
    { 80, 0, VK_F19 }, { 96, 0, VK_F5 }, { 97, 0, VK_F6 }, { 98, 0, VK_F7 }, { 99, 0, VK_F3 }, { 100, 0, VK_F8 }, { 101, 0, VK_F9 }, { 103, 0, VK_F11 }, { 105, 0, VK_F13 },
    { 106, 0, VK_F16 }, { 107, 0, VK_F14 }, { 109, 0, VK_F10 }, { 111, 0, VK_F12 }, { 113, 0, VK_F15 }, { 115, 0, VK_HOME }, { 116, 0, VK_PRIOR }, { 117, 0, VK_DELETE },
    { 118, 0, VK_F4 }, { 119, 0, VK_END }, { 120, 0, VK_F2 }, { 121, 0, VK_NEXT }, { 122, 0, VK_F1 }, { 123, 0, VK_LEFT }, { 124, 0, VK_RIGHT }, { 125, 0, VK_DOWN }, { 126, 0, VK_UP },
};

static UINT vk_of(uint64_t code) {
    for (size_t i = 0; i < ARRAYSIZE(keys); i++) if (keys[i].code == code) return keys[i].vk;
    return 0;
}

// The number of the key that types `ch`. Windows looks a shortcut up by what a key means in the layout in use, and not
// by where it is, so that the number is the same in all of them.
uint64_t bloodcast_key_code(uint64_t ch, uint64_t cmd, uint64_t fallback) {
    if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    for (size_t i = 0; i < ARRAYSIZE(keys); i++) if (keys[i].types && (uint64_t)keys[i].types == ch) return keys[i].code;
    return fallback;
}

// For the same reason the letters never lie on other keys.
uint64_t bloodcast_keys_moved(void) { return 0; }

// The signs of an American keyboard, by scan code, for a layout that has others there.
static const char signs[] = "\0\0" "1234567890-=\0\0qwertyuiop[]\0\0asdfghjkl;'`\0\\zxcvbnm,./";

// What Ctrl and a key mean in the layout in use, or 0. `code` is the scan code, with 256 for the keys that came later.
uint64_t bloodcast_typed_with_cmd(uint64_t code) {
    HKL layout = GetKeyboardLayout(0);
    UINT scan = (UINT)(code & 0xFF), vk = MapVirtualKeyExW(code & 0x100 ? 0xE000 | scan : scan, MAPVK_VSC_TO_VK_EX, layout);
    if (vk >= 'A' && vk <= 'Z') return vk + 32;
    if (vk >= '0' && vk <= '9') return vk;
    UINT ch = vk ? MapVirtualKeyExW(vk, MAPVK_VK_TO_CHAR, layout) : 0;
    if (ch > ' ' && ch < 127) return ch;
    return ch && !(code & 0x100) && scan < sizeof signs - 1 ? (uint64_t)signs[scan] : 0;
}

// --- Waiting for shortcuts, timers and news of the window in front

typedef struct { uint64_t id, code, mods; } Hotkey;
static Hotkey wanted[64];
static size_t wanted_count;
static uint64_t pressed_id;
static HWND ears; // a window that nobody sees

static void follow_front(void);
static void go_on_pasting(UINT_PTR paste);

static INPUT key_of(WORD vk, bool up) {
    bool extended = vk == VK_LEFT || vk == VK_RIGHT || vk == VK_INSERT || vk == VK_RCONTROL || vk == VK_RMENU || vk == VK_LWIN || vk == VK_RWIN;
    HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), NULL));
    return (INPUT){ .type = INPUT_KEYBOARD, .ki = { .wVk = vk, .wScan = (WORD)MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC, layout), .dwFlags = (up ? KEYEVENTF_KEYUP : 0) | (extended ? KEYEVENTF_EXTENDEDKEY : 0) } };
}

static void press_nothing(void) {
    INPUT both[] = { key_of(NO_KEY, false), key_of(NO_KEY, true) };
    SendInput(ARRAYSIZE(both), both, sizeof *both);
}

bool bc_hotkey_pressed(uint64_t id) {
    if (!id || pressed_id) return false;
    pressed_id = id;
    bc_wake();
    return true;
}

static LRESULT CALLBACK hear(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_HOTKEY) {
        if (LOWORD(lp) & (MOD_ALT | MOD_WIN)) press_nothing();
        if (!pressed_id) pressed_id = wp;
        // While there is a palette, its shortcuts come in with its other events.
        HWND palette = bc_palette();
        if (palette) PostMessageW(palette, WM_HOTKEY, wp, lp);
        return 0;
    }
    if (message == WM_TIMER) {
        KillTimer(window, wp);
        go_on_pasting(wp);
        return 0;
    }
    return DefWindowProcW(window, message, wp, lp);
}

static HWND own_ears(void) {
    if (ears) return ears;
    WNDCLASSW kind = { .lpfnWndProc = hear, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"Bloodcast Keys" };
    RegisterClassW(&kind);
    ears = CreateWindowExW(0, kind.lpszClassName, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, kind.hInstance, NULL);
    if (ears) follow_front();
    return ears;
}

void bc_wake(void) { if (ears) PostMessageW(ears, WM_NULL, 0, 0); }

static UINT win_mods(uint64_t mods) { return (mods & HOTKEY_WIN ? MOD_WIN : 0) | (mods & HOTKEY_SHIFT ? MOD_SHIFT : 0) | (mods & HOTKEY_ALT ? MOD_ALT : 0) | (mods & HOTKEY_CTRL ? MOD_CONTROL : 0); }

// Has Windows tell of a shortcut under the number `id`, in place of the one that had it.
uint64_t bloodcast_watch_key(uint64_t id, uint64_t code, uint64_t mods) {
    UINT vk = vk_of(code);
    if (!id || id >= 0xBFFF || !vk || !own_ears()) return 0;
    for (size_t i = 0; i < wanted_count; i++) {
        if (wanted[i].id != id) continue;
        UnregisterHotKey(ears, (int)id);
        wanted[i] = wanted[--wanted_count];
        break;
    }
    if (wanted_count == ARRAYSIZE(wanted) || !RegisterHotKey(ears, (int)id, win_mods(mods) | MOD_NOREPEAT, vk)) return 0;
    wanted[wanted_count++] = (Hotkey){ id, code, mods & 15 };
    return 1;
}

// The number of the shortcut pressed first, once, or 0.
uint64_t bloodcast_pressed_key(void) {
    uint64_t which = pressed_id;
    pressed_id = 0;
    return which;
}

// Gives the shortcuts back.
void bloodcast_drop_keys(void) {
    pressed_id = 0;
    while (wanted_count > 0) UnregisterHotKey(ears, (int)wanted[--wanted_count].id);
}

// Whether somebody has the shortcut already, and it is not us.
static bool is_had(uint64_t code, uint64_t mods) {
    for (size_t i = 0; i < wanted_count; i++) if (wanted[i].code == code && wanted[i].mods == (mods & 15)) return false;
    const int trial = 0xBFFF;
    if (!vk_of(code) || !own_ears()) return false;
    if (!RegisterHotKey(ears, trial, win_mods(mods) | MOD_NOREPEAT, vk_of(code))) return GetLastError() == ERROR_HOTKEY_ALREADY_REGISTERED;
    UnregisterHotKey(ears, trial);
    return false;
}

// Whether Windows uses a shortcut itself. It tells of none, and would give us some of these.
uint64_t bloodcast_shortcut_taken(uint64_t code, uint64_t mods) {
    static const struct { uint8_t vk, mods, may; } own[] = {
        { VK_TAB, HOTKEY_ALT, HOTKEY_SHIFT | HOTKEY_CTRL }, { VK_TAB, HOTKEY_WIN, HOTKEY_SHIFT }, { VK_ESCAPE, HOTKEY_ALT, HOTKEY_SHIFT }, { VK_ESCAPE, HOTKEY_CTRL, HOTKEY_SHIFT },
        { VK_F4, HOTKEY_ALT, 0 }, { 'L', HOTKEY_WIN, 0 }, { VK_SPACE, HOTKEY_WIN, HOTKEY_SHIFT | HOTKEY_CTRL },
        // A debugger has it, and nobody else should.
        { VK_F12, 0, 0 },
    };
    UINT vk = vk_of(code);
    for (size_t i = 0; i < ARRAYSIZE(own); i++) if (own[i].vk == vk && (mods & 15 & ~(uint64_t)own[i].may) == own[i].mods) return 1;
    // Nearly all others with the Windows key are those of the desktop.
    return mods & HOTKEY_WIN && is_had(code, mods);
}

// Whether another app has a shortcut. Windows gives each to one alone.
uint64_t bloodcast_shortcut_kept(uint64_t code, uint64_t mods) { return is_had(code, mods); }

uint64_t bloodcast_shortcut_by_hand(void) { return 0; }

// 1 while Ctrl is held in the palette without any other.
uint64_t bloodcast_holds_command(void) {
    HWND palette = bc_palette();
    if (!palette || GetForegroundWindow() != palette) return 0;
    bool other = (GetKeyState(VK_SHIFT) | GetKeyState(VK_MENU) | GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000;
    return !other && GetKeyState(VK_CONTROL) & 0x8000;
}

// Windows has no way to keep keys from those who listen to all of them.
void bloodcast_hide_keys(uint64_t on) {}

// --- The layouts of the keyboard

static HKL previous_layout, chosen_layout;
static wchar_t *wanted_layout;

static HKL *layouts(int *count) {
    int n = GetKeyboardLayoutList(0, NULL);
    HKL *all = calloc((size_t)n + 1, sizeof *all);
    *count = all ? GetKeyboardLayoutList(n, all) : 0;
    return all;
}

static uint32_t number_of(HKL layout) { return (uint32_t)(uintptr_t)layout; }

// The name of a layout, such as "US" or "Dvorak". The upper half of its handle is the number that it is kept under, or with
// an F in front another one that is noted there, and for an input method all of the handle is.
static bool layout_name(HKL layout, wchar_t *out, DWORD cap) {
    static const wchar_t place[] = L"SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts";
    uint32_t device = HIWORD(number_of(layout)), kind = device & 0xF000;
    wchar_t key[16], id[16], path[128] = L"", at[260];
    DWORD size = sizeof at;
    if (kind == 0xF000) {
        HKEY all;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, place, 0, KEY_READ, &all)) return false;
        for (DWORD i = 0, n = ARRAYSIZE(key); !path[0] && RegEnumKeyExW(all, i, key, &n, NULL, NULL, NULL, NULL) == ERROR_SUCCESS; i++, n = ARRAYSIZE(key)) {
            DWORD room = sizeof id;
            if (RegGetValueW(all, key, L"Layout Id", RRF_RT_REG_SZ, NULL, id, &room) == ERROR_SUCCESS && wcstoul(id, NULL, 16) == (device & 0xFFF)) swprintf(path, ARRAYSIZE(path), L"%ls\\%ls", place, key);
        }
        RegCloseKey(all);
    } else swprintf(path, ARRAYSIZE(path), L"%ls\\%08X", place, (unsigned)(kind == 0xE000 ? number_of(layout) : device));
    if (!path[0]) return false;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, path, L"Layout Display Name", RRF_RT_REG_SZ, NULL, at, &size) == ERROR_SUCCESS && SUCCEEDED(SHLoadIndirectString(at, out, cap, NULL))) return true;
    size = cap * sizeof *out;
    return RegGetValueW(HKEY_LOCAL_MACHINE, path, L"Layout Text", RRF_RT_REG_SZ, NULL, out, &size) == ERROR_SUCCESS;
}

// Writes a line for each layout that the user has: its number, a tab and its name.
uint64_t bloodcast_input_sources(uint8_t *out, size_t cap) {
    int count;
    HKL *all = layouts(&count);
    size_t room = (size_t)count * 400 + 1, n = 0, len;
    wchar_t *list = calloc(room, sizeof *list);
    for (int i = 0; list && i < count; i++) {
        wchar_t locale[LOCALE_NAME_MAX_LENGTH], language[160] = L"", name[160] = L"";
        if (LCIDToLocaleName(MAKELCID(LOWORD(number_of(all[i])), SORT_DEFAULT), locale, ARRAYSIZE(locale), LOCALE_ALLOW_NEUTRAL_NAMES)) GetLocaleInfoEx(locale, LOCALE_SLOCALIZEDDISPLAYNAME, language, ARRAYSIZE(language));
        bool named = layout_name(all[i], name, ARRAYSIZE(name)) && wcscmp(name, language);
        int wrote = swprintf(list + n, room - n, L"%08X\t%ls%ls%ls\n", (unsigned)number_of(all[i]), language, named && language[0] ? L" \u2013 " : L"", named || !language[0] ? name : L"");
        if (wrote > 0) n += (size_t)wrote;
    }
    char *text = bc_utf8(list, &len);
    uint64_t need = text ? bc_give(text, len, out, cap) : 0;
    free(text), free(list), free(all);
    return need;
}

// An input method types Latin letters only when it is told to.
static bool is_latin(HKL layout) {
    WORD language = PRIMARYLANGID(LOWORD(number_of(layout)));
    if (language == LANG_CHINESE || language == LANG_JAPANESE || language == LANG_KOREAN) return false;
    BYTE none[256] = { 0 };
    wchar_t typed[8];
    // 4: what the user typed before stays as it is.
    return ToUnicodeEx('A', MapVirtualKeyExW('A', MAPVK_VK_TO_VSC, layout), none, typed, ARRAYSIZE(typed), 4, layout) == 1 && typed[0] == 'a';
}

// Notes the layout in use, before the palette switches to the one that is set.
void bloodcast_prepare_input(const uint8_t *name, size_t len) {
    if (previous_layout || !own_ears()) return;
    previous_layout = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), NULL));
    free(wanted_layout);
    wanted_layout = bc_wide(name, len);
}

static void choose_layout(void) {
    if (!wanted_layout) return;
    int count;
    HKL *all = layouts(&count), now = GetKeyboardLayout(0), to = NULL;
    if (!wcscmp(wanted_layout, L"latin")) {
        if (is_latin(now)) to = now;
        for (int i = 0; i < count && !to; i++) if (is_latin(all[i])) to = all[i];
    } else {
        uint32_t number = (uint32_t)wcstoul(wanted_layout, NULL, 16);
        for (int i = 0; i < count && !to; i++) if (number && number_of(all[i]) == number) to = all[i];
    }
    free(all), free(wanted_layout);
    wanted_layout = NULL;
    if (to && to != now && ActivateKeyboardLayout(to, 0)) chosen_layout = to;
}

static bool told_of_keys;

// The palette got the keyboard.
void bloodcast_has_keys(void) { told_of_keys = true; }

// Gives the palette the keyboard when it was just shown, and the layout that is set.
void bloodcast_focus_input(void) {
    HWND palette = bc_palette();
    if (!told_of_keys && palette && IsWindowVisible(palette) && GetForegroundWindow() != palette && !SetForegroundWindow(palette)) {
        // Windows listens to whoever had the last input.
        press_nothing();
        SetForegroundWindow(palette);
    }
    told_of_keys = false;
    choose_layout();
}

void bc_restore_input(void) {
    HKL before = previous_layout, ours = chosen_layout;
    previous_layout = chosen_layout = NULL;
    // A change that the user made meanwhile stays.
    if (!before || !ours || before == ours || GetKeyboardLayout(0) != ours) return;
    ActivateKeyboardLayout(before, 0);
    // A window that has the keyboard already takes over ours in a moment, and keeps it unless it is asked not to.
    HWND front = GetForegroundWindow();
    if (front && GetWindowThreadProcessId(front, NULL) != GetCurrentThreadId()) PostMessageW(front, WM_INPUTLANGCHANGEREQUEST, 0, (LPARAM)before);
}

// Blood draws the switches of the setup itself. Only a Mac has others.
uint64_t bloodcast_switches(const uint8_t *lines, size_t lines_len, const float *rects, size_t rects_len) { return 0; }
uint64_t bloodcast_switch_event(uint8_t *out, size_t out_len) { return 0; }

// --- This program

static bool which_file(const wchar_t *path, FILE_ID_INFO *out) {
    HANDLE file = CreateFileW(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return false;
    bool ok = GetFileInformationByHandleEx(file, FileIdInfo, out, sizeof *out);
    CloseHandle(file);
    return ok;
}

// 1 once when another program lies where this one was started. Windows lets nobody write over one that runs, so the old
// one was moved away, and Windows knows where to, or it was deleted.
uint64_t bloodcast_replaced(void) {
    static bool told;
    static wchar_t started[32768], runs[32768];
    DWORD len = ARRAYSIZE(runs);
    FILE_ID_INFO there, ours;
    if (told || !GetModuleFileNameW(NULL, started, ARRAYSIZE(started)) || !which_file(started, &there)) return 0;
    if (QueryFullProcessImageNameW(GetCurrentProcess(), 0, runs, &len) && which_file(runs, &ours) && !memcmp(&there, &ours, sizeof ours)) return 0;
    return told = true;
}

// --- Other apps

static HWND target, in, before; // what the palette was opened over, where the user was last, and where before that
static bool covered;
static ULONGLONG left_at;

static bool is_kind(HWND window, const wchar_t *kind) {
    wchar_t name[64];
    return GetClassNameW(window, name, ARRAYSIZE(name)) && !wcscmp(name, kind);
}

static DWORD pid_of(HWND window) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    return pid;
}

typedef struct { DWORD frame, inside; } Framed;

static BOOL CALLBACK look_inside(HWND child, LPARAM to) {
    Framed *f = (Framed *)to;
    DWORD pid = pid_of(child);
    if (pid == f->frame || !is_kind(child, L"Windows.UI.Core.CoreWindow")) return TRUE;
    f->inside = pid;
    return FALSE;
}

DWORD bc_process_of(HWND window) {
    Framed f = { pid_of(window), 0 };
    if (is_kind(window, L"ApplicationFrameWindow")) EnumChildWindows(window, look_inside, (LPARAM)&f);
    return f.inside ? f.inside : f.frame;
}

static bool is_own(HWND window) { return pid_of(window) == GetCurrentProcessId(); }

// The desktop, which has icons, but takes no text.
static bool is_desktop(HWND window) { return is_kind(window, L"Progman") || is_kind(window, L"WorkerW"); }

// What belongs to Windows, and only asks or tells something over the app that the user is in: the taskbar, Start, the search.
static bool is_message(HWND window) {
    static const wchar_t *const kinds[] = {
        L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"NotifyIconOverflowWindow", L"TopLevelWindowForOverflowXamlIsland", L"Windows.UI.Core.CoreWindow", L"XamlExplorerHostIslandWindow",
        L"MultitaskingViewFrame", L"TaskSwitcherWnd", L"ForegroundStaging", L"Xaml_WindowedPopupClass", L"#32768",
    };
    for (size_t i = 0; i < ARRAYSIZE(kinds); i++) if (is_kind(window, kinds[i])) return true;
    return false;
}

bool bc_is_app_window(HWND window) {
    if (!window || !IsWindowVisible(window) || GetAncestor(window, GA_ROOT) != window || is_desktop(window) || is_message(window)) return false;
    LONG_PTR how = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (how & WS_EX_APPWINDOW) return true;
    return !(how & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) && !GetWindow(window, GW_OWNER);
}

// The app's own window behind a dialog of it.
static HWND owner_of(HWND window) { return window ? GetAncestor(window, GA_ROOTOWNER) : NULL; }

// Where the user can write: also in a window without a place in the taskbar.
static bool takes_keys(HWND window) { return window && IsWindow(window) && !is_own(window) && !is_desktop(window) && !is_message(window); }

static bool counts(HWND window) { return takes_keys(window) && IsWindowVisible(window) && !IsIconic(window); }

static void now_in(HWND window) {
    if (!takes_keys(window) || window == in) return;
    before = in;
    left_at = GetTickCount64();
    in = window;
}

static void CALLBACK front_changed(HWINEVENTHOOK hook, DWORD event, HWND window, LONG object, LONG child, DWORD thread, DWORD at) {
    HWND front = GetForegroundWindow();
    now_in(front);
    if (chosen_layout && front && front != bc_palette()) bc_restore_input();
}

static void follow_front(void) {
    now_in(GetForegroundWindow());
    SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, NULL, front_changed, 0, 0, WINEVENT_OUTOFCONTEXT);
}

static BOOL CALLBACK topmost(HWND window, LPARAM found) {
    int cloaked = 0;
    if (is_own(window) || !bc_is_app_window(window) || IsIconic(window)) return TRUE;
    DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    if (cloaked) return TRUE;
    *(HWND *)found = window;
    return FALSE;
}

// The window behind Bloodcast or behind a message. What is on top only counts when nobody knows where the user was.
static HWND window_behind(void) {
    if (counts(in)) return in;
    if (counts(before)) return before;
    HWND top = NULL;
    EnumWindows(topmost, (LPARAM)&top);
    return top;
}

// The program of a process, with `\`, to free, or NULL.
static wchar_t *program_of(DWORD pid) {
    HANDLE process = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : NULL;
    DWORD len = 32768;
    wchar_t *path = process ? calloc(len, sizeof *path) : NULL;
    bool ok = path && QueryFullProcessImageNameW(process, 0, path, &len);
    if (process) CloseHandle(process);
    if (!ok) free(path), path = NULL;
    return path;
}

// The ID of an app that was installed as a package, as in `shell:AppsFolder/ID`.
static bool app_id_of(DWORD pid, wchar_t *out, UINT32 cap) {
    HANDLE process = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : NULL;
    bool ok = process && GetApplicationUserModelId(process, &cap, out) == ERROR_SUCCESS;
    if (process) CloseHandle(process);
    return ok;
}

// What the program at `path` says it is, or else its file is called, to free.
static wchar_t *described(const wchar_t *path) {
    static const wchar_t *const what[] = { L"FileDescription", L"ProductName" };
    wchar_t *name = NULL;
    DWORD size = GetFileVersionInfoSizeW(path, NULL);
    void *info = size ? malloc(size) : NULL;
    struct { WORD language, page; } *first;
    UINT len;
    if (info && GetFileVersionInfoW(path, 0, size, info) && VerQueryValueW(info, L"\\VarFileInfo\\Translation", (void **)&first, &len) && len >= sizeof *first) {
        for (int i = 0; i < 2 && !name; i++) {
            wchar_t at[80], *said;
            swprintf(at, ARRAYSIZE(at), L"\\StringFileInfo\\%04x%04x\\%ls", first->language, first->page, what[i]);
            if (!VerQueryValueW(info, at, (void **)&said, &len) || !len) continue;
            said += wcsspn(said, L" \t");
            if (*said) name = _wcsdup(said);
        }
    }
    free(info);
    if (!name) {
        name = _wcsdup(PathFindFileNameW(path));
        if (name) PathRemoveExtensionW(name);
    }
    for (wchar_t *c = name; c && *c; c++) if (*c < ' ') *c = ' ';
    size_t n = name ? wcslen(name) : 0;
    while (n && name[n - 1] == ' ') name[--n] = 0;
    return name;
}

static wchar_t *packaged_name(const wchar_t *id) {
    IShellItem *item = NULL;
    wchar_t *said = NULL, *name = NULL;
    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(SHCreateItemInKnownFolder(&FOLDERID_AppsFolder, 0, id, &IID_IShellItem, (void **)&item))) {
        if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_NORMALDISPLAY, &said))) name = _wcsdup(said);
        IShellItem_Release(item);
    }
    CoTaskMemFree(said);
    if (SUCCEEDED(com)) CoUninitialize();
    return name;
}

// What people call the app of a process, to free, or NULL. Only the main thread asks.
static wchar_t *app_name(DWORD pid) {
    static wchar_t *last_path, *last_name;
    wchar_t id[256], *path;
    bool packaged = app_id_of(pid, id, ARRAYSIZE(id));
    path = packaged ? _wcsdup(id) : program_of(pid);
    if (!path) return NULL;
    if (last_path && !wcscmp(path, last_path)) {
        free(path);
        return last_name ? _wcsdup(last_name) : NULL;
    }
    wchar_t *name = packaged ? packaged_name(path) : NULL;
    if (!name) {
        wchar_t *program = packaged ? program_of(pid) : _wcsdup(path);
        name = program ? described(program) : NULL;
        free(program);
    }
    free(last_path), free(last_name);
    last_path = path, last_name = name;
    return name ? _wcsdup(name) : NULL;
}

// Writes the name of the app that the user is in, or nothing when that is this one or none is. With `remember`, its window
// becomes the one that is pasted into.
uint64_t bloodcast_front_app(uint64_t remember, uint8_t *out, size_t cap) {
    own_ears();
    HWND front = GetForegroundWindow(), window = front;
    now_in(front);
    if (!front || is_message(front)) window = window_behind();
    else if (is_own(front)) window = remember ? window_behind() : NULL;
    else if (is_desktop(front)) window = NULL;
    if (remember) {
        target = window;
        covered = window && window != front;
    }
    size_t len = 0;
    wchar_t *name = window ? app_name(bc_process_of(window)) : NULL;
    char *text = name ? bc_utf8(name, &len) : NULL;
    uint64_t need = text ? bc_give(text, len, out, cap) : 0;
    free(text), free(name);
    return need;
}

HWND bc_target_window(void) { return target && IsWindow(target) ? target : NULL; }

// The window the palette was opened over, or 0. A handle has 32 bits.
int64_t bloodcast_target(void) { return (int64_t)(uint32_t)(uintptr_t)bc_target_window(); }

// Whether something else was in front of it, so that Windows does not go back to it by itself.
uint64_t bloodcast_target_covered(void) { return bc_target_window() && covered; }

static bool is_same_app(HWND a, HWND b) { return a == b || owner_of(a) == owner_of(b) || bc_process_of(a) == bc_process_of(b); }

// Whether the user is still in it, or in Bloodcast.
uint64_t bloodcast_target_stays(void) {
    HWND front = GetForegroundWindow();
    return !front || is_own(front) || is_message(front) || (bc_target_window() && is_same_app(front, target));
}

// Where the keyboard went when the palette lost it: 0 nowhere, as while Windows passes it on, or 2 to another app or window.
uint64_t bloodcast_keys_went(void) {
    HWND front = GetForegroundWindow(), palette = bc_palette();
    return front && front != palette && !(palette && owner_of(front) == palette) ? 2 : 0;
}

// --- What a copy is from, and which apps run

typedef struct { wchar_t *text; size_t len, room; } Text;

static void add(Text *to, const wchar_t *more) {
    size_t n = wcslen(more);
    if (to->len + n + 1 > to->room) {
        size_t room = (to->len + n + 1) * 2;
        wchar_t *text = realloc(to->text, room * sizeof *text);
        if (!text) return;
        to->text = text, to->room = room;
    }
    wmemcpy(to->text + to->len, more, n + 1);
    to->len += n;
}

static bool has_line(const Text *all, const wchar_t *line) {
    size_t n = wcslen(line);
    for (const wchar_t *at = all->text; at && *at;) {
        size_t len = wcscspn(at, L"\n");
        if (len == n && !wcsncmp(at, line, n)) return true;
        at += len + (at[len] != 0);
    }
    return false;
}

static void add_line(Text *all, const wchar_t *line) {
    if (!line || !*line || has_line(all, line)) return;
    add(all, line);
    add(all, L"\n");
}

// A shortcut in the Start menu, and the program that it starts.
typedef struct { wchar_t *at, *starts; } Link;
static SRWLOCK lock = SRWLOCK_INIT;
static Link *links;
static size_t link_count;

static void read_link(IShellLinkW *link, IPersistFile *file, const wchar_t *at, Link **all, size_t *count) {
    wchar_t starts[MAX_PATH] = L"", with[8] = L"";
    if (FAILED(IPersistFile_Load(file, at, STGM_READ)) || IShellLinkW_GetPath(link, starts, ARRAYSIZE(starts), NULL, 0) != S_OK || !starts[0]) return;
    // One with arguments is about something else than the program: a script, or a page in the browser.
    IShellLinkW_GetArguments(link, with, ARRAYSIZE(with));
    Link *more = with[0] ? NULL : realloc(*all, (*count + 1) * sizeof *more);
    if (!more) return;
    *all = more;
    more[(*count)++] = (Link){ _wcsdup(at), _wcsdup(starts) };
}

static void read_links(const wchar_t *folder, int depth, IShellLinkW *link, IPersistFile *file, Link **all, size_t *count) {
    wchar_t at[1024];
    WIN32_FIND_DATAW one;
    if (swprintf(at, ARRAYSIZE(at), L"%ls\\*", folder) < 0) return;
    HANDLE list = FindFirstFileExW(at, FindExInfoBasic, &one, FindExSearchNameMatch, NULL, 0);
    if (list == INVALID_HANDLE_VALUE) return;
    do {
        if (one.cFileName[0] == '.' || swprintf(at, ARRAYSIZE(at), L"%ls\\%ls", folder, one.cFileName) < 0) continue;
        if (one.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth && !(one.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) read_links(at, depth - 1, link, file, all, count);
        } else if (!_wcsicmp(PathFindExtensionW(at), L".lnk")) read_link(link, file, at, all, count);
    } while (FindNextFileW(list, &one));
    FindClose(list);
}

static void find_links(void) {
    IShellLinkW *link = NULL;
    IPersistFile *file = NULL;
    Link *all = NULL;
    size_t count = 0;
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link))) return;
    if (SUCCEEDED(IShellLinkW_QueryInterface(link, &IID_IPersistFile, (void **)&file))) {
        const KNOWNFOLDERID *const places[] = { &FOLDERID_Programs, &FOLDERID_CommonPrograms };
        for (size_t i = 0; i < ARRAYSIZE(places); i++) {
            wchar_t *folder = NULL;
            if (SUCCEEDED(SHGetKnownFolderPath(places[i], 0, NULL, &folder))) read_links(folder, 8, link, file, &all, &count);
            CoTaskMemFree(folder);
        }
        IPersistFile_Release(file);
    }
    IShellLinkW_Release(link);
    AcquireSRWLockExclusive(&lock);
    Link *old = links;
    size_t old_count = link_count;
    links = all, link_count = count;
    ReleaseSRWLockExclusive(&lock);
    for (size_t i = 0; i < old_count; i++) free(old[i].at), free(old[i].starts);
    free(old);
}

// The shortcuts that start `program`, or only their names.
static void add_links(Text *all, const wchar_t *program, bool names) {
    AcquireSRWLockShared(&lock);
    for (size_t i = 0; program && i < link_count; i++) {
        if (!links[i].at || !links[i].starts || _wcsicmp(links[i].starts, program)) continue;
        wchar_t *said = _wcsdup(names ? PathFindFileNameW(links[i].at) : links[i].at);
        if (said && names) PathRemoveExtensionW(said);
        add_line(all, said);
        free(said);
    }
    ReleaseSRWLockShared(&lock);
}

static void add_names(Text *all, DWORD pid) {
    wchar_t id[256], *name = app_name(pid), *program = program_of(pid);
    add_line(all, name);
    if (app_id_of(pid, id, ARRAYSIZE(id))) add_line(all, id);
    if (program) {
        add_links(all, program, true);
        wchar_t *file = PathFindFileNameW(program);
        add_line(all, file);
        PathRemoveExtensionW(file);
        add_line(all, file);
    }
    free(name), free(program);
}

// Writes the name of the app that something was copied in just now, or an empty line when nobody can say, and then in a line each
// what else it and any other app that it may be from are called. Nothing for a copy of our own.
uint64_t bloodcast_copied_in(uint8_t *out, size_t cap) {
    own_ears();
    HWND front = GetForegroundWindow(), owner = GetClipboardOwner();
    DWORD from = owner ? pid_of(owner) : 0;
    if (from == GetCurrentProcessId()) return 0;
    now_in(front);
    HWND shown = !front || is_own(front) || is_desktop(front) ? NULL : is_message(front) ? window_behind() : front;
    DWORD pid = shown ? bc_process_of(shown) : 0;
    Text all = { 0 }, others = { 0 };
    wchar_t *name = app_name(pid ? pid : from);
    // The one that holds the clipboard may be a helper of the app in front, or work in the background on its own.
    add_names(&others, pid);
    if (from != pid) add_names(&others, from);
    if (in && in != shown && IsWindow(in)) add_names(&others, bc_process_of(in));
    if (before && GetTickCount64() - left_at < 1000 && IsWindow(before)) add_names(&others, bc_process_of(before));
    if (name) add(&all, name);
    add(&all, L"\n");
    if (others.text) add(&all, others.text);
    size_t len = 0;
    char *text = bc_utf8(all.text, &len);
    // What does not fit is left out, a whole line at a time.
    while (text && len > cap) {
        text[len - 1] = 0;
        char *last = strrchr(text, '\n');
        len = last ? (size_t)(last - text) + 1 : 0;
        text[len] = 0;
    }
    uint64_t need = text ? bc_give(text, len, out, cap) : 0;
    free(text), free(all.text), free(others.text), free(name);
    return need;
}

static BOOL CALLBACK add_running(HWND window, LPARAM to) {
    Text *all = (Text *)to;
    if (is_own(window) || !bc_is_app_window(window) || !GetWindowTextLengthW(window)) return TRUE;
    // An app from the Store whose window is not there is asleep. Nobody sees it run.
    int cloaked = 0;
    if (is_kind(window, L"ApplicationFrameWindow")) DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    if (cloaked) return TRUE;
    DWORD pid = bc_process_of(window);
    wchar_t id[256], at[300], *program;
    if (app_id_of(pid, id, ARRAYSIZE(id))) {
        swprintf(at, ARRAYSIZE(at), L"shell:AppsFolder\\%ls", id);
        add_line(all, at);
        return TRUE;
    }
    program = program_of(pid);
    add_line(all, program);
    add_links(all, program, false);
    free(program);
    return TRUE;
}

static int by_text(const void *a, const void *b) { return wcscmp(*(wchar_t *const *)a, *(wchar_t *const *)b); }

// The same apps always in the same order, or they look like others.
static void sort_lines(Text *all) {
    wchar_t *lines[512], *rest = NULL, *copy = all->text ? _wcsdup(all->text) : NULL;
    size_t n = 0;
    if (!copy) return;
    for (wchar_t *line = wcstok_s(copy, L"\n", &rest); line && n < ARRAYSIZE(lines); line = wcstok_s(NULL, L"\n", &rest)) lines[n++] = line;
    qsort(lines, n, sizeof *lines, by_text);
    all->len = 0;
    for (size_t i = 0; i < n; i++) add(all, lines[i]), add(all, L"\n");
    free(copy);
}

// The answer to `bloodcast_ask_around`, until it is taken. Only the last question gets one.
static char *around;
static size_t around_len;
static LONG asked;

typedef struct { LONG number; HWND over; } Question;

static DWORD WINAPI answer(void *data) {
    static ULONGLONG links_at;
    static SRWLOCK reading = SRWLOCK_INIT;
    Question q = *(Question *)data;
    free(data);
    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    AcquireSRWLockExclusive(&reading);
    if (!links_at) find_links(), links_at = GetTickCount64();
    ReleaseSRWLockExclusive(&reading);
    Text running = { 0 }, all = { 0 };
    EnumWindows(add_running, (LPARAM)&running);
    sort_lines(&running);
    wchar_t rights[64];
    swprintf(rights, ARRAYSIZE(rights), L"%d\t%llu\n", q.over && bc_can_reach(q.over), (unsigned long long)bloodcast_window_powers());
    add(&all, rights);
    if (running.text) add(&all, running.text);
    size_t len = 0;
    char *text = bc_utf8_path(all.text, &len);
    free(running.text), free(all.text);
    AcquireSRWLockExclusive(&lock);
    if (q.number == asked) {
        free(around);
        around = text, around_len = len;
        text = NULL;
    }
    ReleaseSRWLockExclusive(&lock);
    free(text);
    bc_wake();
    // For the next time: something may have been installed since.
    AcquireSRWLockExclusive(&reading);
    if (GetTickCount64() - links_at > 60000) find_links(), links_at = GetTickCount64();
    ReleaseSRWLockExclusive(&reading);
    if (SUCCEEDED(com)) CoUninitialize();
    return 0;
}

// Finds out in the background whether Bloodcast may paste into the window remembered by `bloodcast_front_app`, what it may do
// with windows, and which apps run. The answer comes through `bloodcast_around`.
void bloodcast_ask_around(void) {
    own_ears();
    Question *q = malloc(sizeof *q);
    if (!q) return;
    AcquireSRWLockExclusive(&lock);
    *q = (Question){ ++asked, bc_target_window() };
    free(around);
    around = NULL;
    ReleaseSRWLockExclusive(&lock);
    HANDLE thread = CreateThread(NULL, 0, answer, q, 0, NULL);
    if (thread) CloseHandle(thread);
    else answer(q);
}

// Writes that answer, once: a line with 1 when Bloodcast may paste, else 0, a tab and `bloodcast_window_powers`, then for each
// running app its program, and the shortcuts in the Start menu that start it, or `shell:AppsFolder/` and its ID. Returns the
// length, or 0 while there is nothing new. When `out` is too small it only returns the length.
uint64_t bloodcast_around(uint8_t *out, size_t cap) {
    AcquireSRWLockExclusive(&lock);
    uint64_t need = around ? bc_give(around, around_len, out, cap) : 0;
    if (need && need <= cap) {
        free(around);
        around = NULL;
    }
    ReleaseSRWLockExclusive(&lock);
    return need;
}

// --- Pasting

// How much a process may do, or 0 when it does not say.
static DWORD level_of(HANDLE process) {
    HANDLE token = NULL;
    union { TOKEN_MANDATORY_LABEL label; BYTE room[128]; } is;
    DWORD size, level = 0;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return 0;
    if (GetTokenInformation(token, TokenIntegrityLevel, &is, sizeof is, &size)) {
        PSID who = is.label.Label.Sid;
        level = *GetSidSubAuthority(who, (DWORD)(*GetSidSubAuthorityCount(who) - 1));
    }
    CloseHandle(token);
    return level;
}

// Windows drops the keys pressed for a program that runs as an administrator, unless we do too.
bool bc_can_reach(HWND window) {
    DWORD pid = window && IsWindow(window) ? pid_of(window) : 0, ours = level_of(GetCurrentProcess());
    if (!pid) return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    DWORD theirs = process ? level_of(process) : 0;
    if (process) CloseHandle(process);
    return theirs && theirs <= ours;
}

// Windows asks nobody: 2, everywhere. What runs as an administrator is left out by `bloodcast_can_paste`.
uint64_t bloodcast_paste_rights(void) { return 2; }
uint64_t bloodcast_can_paste(void) { return bc_can_reach(bc_target_window()); }
uint64_t bloodcast_ask_paste(void) { return 0; }

static bool target_in_front(void) {
    HWND front = GetForegroundWindow();
    return bc_target_window() && front && (front == target || owner_of(front) == owner_of(target));
}

bool bc_to_target(void) {
    if (!bc_target_window()) return false;
    if (target_in_front() || SetForegroundWindow(target)) return true;
    press_nothing();
    return SetForegroundWindow(target);
}

static const WORD holds[] = { VK_LCONTROL, VK_RCONTROL, VK_LSHIFT, VK_RSHIFT, VK_LMENU, VK_RMENU, VK_LWIN, VK_RWIN };

static bool any_held(void) {
    for (size_t i = 0; i < ARRAYSIZE(holds); i++) if (GetAsyncKeyState(holds[i]) & 0x8000) return true;
    return false;
}

// Lets go of what is still held from a shortcut, then presses `key` `count` times, with `with` if that is a key.
static bool press(WORD with, WORD key, int64_t count) {
    size_t n = 0;
    INPUT *all = calloc(ARRAYSIZE(holds) + 4 + 2 * (size_t)count, sizeof *all);
    if (!all) return false;
    if (any_held()) all[n++] = key_of(NO_KEY, false), all[n++] = key_of(NO_KEY, true);
    for (size_t i = 0; i < ARRAYSIZE(holds); i++) if (GetAsyncKeyState(holds[i]) & 0x8000) all[n++] = key_of(holds[i], true);
    if (with) all[n++] = key_of(with, false);
    for (int64_t i = 0; i < count; i++) all[n++] = key_of(key, false), all[n++] = key_of(key, true);
    if (with) all[n++] = key_of(with, true);
    bool ok = SendInput((UINT)n, all, sizeof *all) == n;
    free(all);
    return ok;
}

// These have Ctrl+V for something else.
static bool pastes_by_insert(HWND window) { return is_kind(window, L"mintty") || is_kind(window, L"PuTTY") || is_kind(window, L"KiTTY"); }

// The most characters that the cursor goes back. Farther away, it stays at the end.
#define MOST_BACK 2000

typedef struct { HWND into; int64_t back; int tries, there; bool pasted; size_t len; uint8_t sorry[]; } Paste;
static unsigned under_way;

unsigned bc_pasting(void) { return under_way; }

static void done_pasting(Paste *p, bool ok) {
    if (!ok) bloodcast_tell(p->sorry, p->len);
    under_way--;
    free(p);
}

// Waits for the window to come forward and for the user to let go of a shortcut. If another app comes forward instead, nothing
// is pressed, and what was chosen stays on the clipboard.
static void go_on_pasting(UINT_PTR paste) {
    Paste *p = (Paste *)paste;
    bool there = target == p->into && target_in_front();
    if (p->pasted) {
        if (there) press(0, p->back < 0 ? VK_RIGHT : VK_LEFT, llabs(p->back));
        done_pasting(p, true);
        return;
    }
    // It needs a moment more to take the keyboard.
    p->there = there ? p->there + 1 : 0;
    if (p->there > 2 && (!any_held() || p->tries < 5)) {
        bool insert = pastes_by_insert(target), ok = press(insert ? VK_LSHIFT : VK_LCONTROL, insert ? VK_INSERT : 'V', 1);
        if (!ok || !p->back) {
            done_pasting(p, ok);
            return;
        }
        p->pasted = true;
        // Some apps paste a moment after the key.
        SetTimer(ears, paste, 120, NULL);
        return;
    }
    if (p->tries-- <= 0 || target != p->into) {
        done_pasting(p, false);
        return;
    }
    if (!there && p->tries % 10 == 9) bc_to_target();
    SetTimer(ears, paste, 20, NULL);
}

// Presses Ctrl+V in the window remembered by `bloodcast_front_app`, once the palette has made way for it, and then moves the
// cursor `back` characters. Says `sorry` when that did not work.
void bloodcast_paste(int64_t back, const uint8_t *sorry, size_t len) {
    Paste *p = bloodcast_can_paste() && own_ears() ? calloc(1, sizeof *p + len) : NULL;
    if (!p) {
        bloodcast_tell(sorry, len);
        return;
    }
    *p = (Paste){ .into = target, .back = back > MOST_BACK || back < -MOST_BACK ? 0 : back, .tries = 30, .len = len };
    memcpy(p->sorry, sorry, len);
    under_way++;
    SetTimer(ears, (UINT_PTR)p, 20, NULL);
}
