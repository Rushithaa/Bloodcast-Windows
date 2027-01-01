// The palette's window: where it is, what is pressed in it, and how it stands among the others. Blood makes the window and
// draws in it. What Blood has no message for is heard here, before it gets to Blood.
#include "palette.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <math.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <windowsx.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include "../turn.inc"

#define WATCH 0xB100D
#define A_HAND 3 // points that a hand moves which only wants to press

PaletteFade bc_palette_fade;

static int64_t right_at = -1;
// The last press of the left button on the palette. `x` and `y` are points from its corner.
static struct { float x, y; LONG time; bool down, twice, moves, moved; } press;
static bool plain;

float bc_scale_of(HWND window) {
    UINT dpi = window ? GetDpiForWindow(window) : 0;
    return dpi >= 48 ? (float)dpi / 96 : 1;
}

bool bc_palette_turned(void) { return turned[TURN_PALETTE].width > 0; }

static BOOL CALLBACK is_settings(HWND window, LPARAM out) {
    DWORD process = 0;
    wchar_t of[32];
    GetWindowThreadProcessId(window, &process);
    if (process != GetCurrentProcessId() || window == bc_palette() || !GetClassNameW(window, of, 32) || wcscmp(of, L"BloodUiWindowClass")) return TRUE;
    *(HWND *)out = window;
    return FALSE;
}

static HWND settings_window(void) {
    static HWND known;
    if (known && IsWindow(known)) return known;
    known = NULL;
    EnumWindows(is_settings, (LPARAM)&known);
    return known;
}

// --- What is pressed

static LPARAM turned_point(HWND window, int which, UINT msg, LPARAM lp) {
    Turned *t = &turned[which];
    if (!(t->width > 0)) return lp;
    const float scale = bc_scale_of(window);
    float x = turn_pointer(t, (float)GET_X_LPARAM(lp) / scale, (float)GET_Y_LPARAM(lp) / scale, msg == WM_LBUTTONDOWN, msg == WM_LBUTTONUP);
    return MAKELPARAM((short)lroundf(x * scale), GET_Y_LPARAM(lp));
}

static void note_press(HWND window, LPARAM lp) {
    const float scale = bc_scale_of(window), x = (float)GET_X_LPARAM(lp) / scale, y = (float)GET_Y_LPARAM(lp) / scale;
    const LONG now = GetMessageTime();
    const bool twice = press.time && !press.twice && !press.moved && (DWORD)(now - press.time) <= GetDoubleClickTime()
        && fabsf(x - press.x) * 2 <= (float)GetSystemMetrics(SM_CXDOUBLECLK) && fabsf(y - press.y) * 2 <= (float)GetSystemMetrics(SM_CYDOUBLECLK);
    press = (typeof(press)){ .x = x, .y = y, .time = now ? now : 1, .down = true, .twice = twice };
}

static void carry(HWND window) {
    POINT at;
    RECT is;
    if (!GetCursorPos(&at) || !GetWindowRect(window, &is)) return;
    // Another display may have other pixels, and it stays under the same point of the hand.
    const float scale = bc_scale_of(window);
    const int x = at.x - (int)lroundf(press.x * scale), y = at.y - (int)lroundf(press.y * scale);
    if (!press.moved && abs(x - is.left) < A_HAND * scale && abs(y - is.top) < A_HAND * scale) return;
    press.moved = true;
    if (x != is.left || y != is.top) SetWindowPos(window, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void look_through(HWND window);

static LRESULT CALLBACK watch(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR which) {
    const bool palette = which == TURN_PALETTE;
    switch (msg) {
        case WM_NCDESTROY:
            RemoveWindowSubclass(window, watch, id);
            break;
        case WM_MOUSEMOVE:
            if (palette && press.moves) {
                if (wp & MK_LBUTTON) return carry(window), 0;
                press.down = press.moves = false;
            }
            lp = turned_point(window, (int)which, msg, lp);
            break;
        case WM_LBUTTONDOWN:
            if (palette) note_press(window, lp);
            lp = turned_point(window, (int)which, msg, lp);
            break;
        case WM_LBUTTONUP:
            if (palette) press.down = press.moves = false;
            lp = turned_point(window, (int)which, msg, lp);
            break;
        case WM_CAPTURECHANGED:
            if (palette && (HWND)lp != window) press.down = press.moves = false;
            break;
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
            if (turned[which].width > 0) {
                POINT at = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
                ScreenToClient(window, &at);
                LPARAM in = turned_point(window, (int)which, msg, MAKELPARAM(at.x, at.y));
                at = (POINT){ GET_X_LPARAM(in), GET_Y_LPARAM(in) };
                ClientToScreen(window, &at);
                lp = MAKELPARAM(at.x, at.y);
            }
            break;
        case WM_RBUTTONDOWN:
            if (palette) {
                LPARAM in = turned_point(window, TURN_PALETTE, msg, lp);
                const float scale = bc_scale_of(window);
                right_at = (int64_t)fmaxf(0, (float)GET_X_LPARAM(in) / scale) * 65536 + (int64_t)fmaxf(0, (float)GET_Y_LPARAM(in) / scale);
            }
            return 0;
        case WM_RBUTTONUP: // No menu of the system's own.
            return 0;
        case WM_EXITSIZEMOVE:
            // Windows kept to itself that the button was let go. Outside of everything it is no click.
            PostMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(-1, -1));
            break;
        case WM_WINDOWPOSCHANGED: {
            LRESULT r = DefSubclassProc(window, msg, wp, lp);
            const WINDOWPOS *now = (const WINDOWPOS *)lp;
            if (palette && now->flags & SWP_HIDEWINDOW) bc_films_hide();
            else if (palette && !(now->flags & SWP_NOMOVE)) bc_films_follow();
            return r;
        }
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
        case WM_DWMCOMPOSITIONCHANGED: {
            // Blood asks for a backdrop of its own on some of these.
            LRESULT r = DefSubclassProc(window, msg, wp, lp);
            if (palette) look_through(window);
            return r;
        }
        default: break;
    }
    return DefSubclassProc(window, msg, wp, lp);
}

static HWND watched(int which) {
    HWND window = which == TURN_PALETTE ? bc_palette() : settings_window();
    DWORD_PTR known;
    if (window && !GetWindowSubclass(window, watch, WATCH, &known)) {
        SetWindowSubclass(window, watch, WATCH, (DWORD_PTR)which);
        if (which == TURN_PALETTE) press = (typeof(press)){}, look_through(window);
    }
    return window;
}

// Where the palette was right-clicked since the last call, as x * 65536 + y in whole points from its top left, or -1. Blood
// has no message for the right button, so the first call begins to listen for it.
int64_t bloodcast_right_click(void) {
    watched(TURN_PALETTE);
    int64_t at = right_at;
    right_at = -1;
    return at;
}

// On a Mac the glass swings here. Windows lets nobody bend what is behind a window, so there is nothing to swing.
void bloodcast_nudge(void) {}

// The palette was just pressed where nothing is. Moves it along with the pointer until that is let go, and returns 1.
// Returns 2 for the second click of a double click, and else 0 when the button is up already.
uint64_t bloodcast_grab_palette(void) {
    HWND window = watched(TURN_PALETTE);
    if (!window || !IsWindowVisible(window)) return 0;
    if (press.twice) return 2;
    if (!press.down) return 0;
    press.moves = true;
    return 1;
}

uint64_t bloodcast_holds_palette(void) { return press.down; }

// Presses and releases the right button, or the left one with Control, at a point of the palette, for the self-check. With
// Control it is no right click on Windows.
void bloodcast_right_press(float x, float y, uint64_t control) {
    HWND window = watched(TURN_PALETTE);
    if (!window) return;
    if (turned[TURN_PALETTE].width > 0) x = turn_box(&turned[TURN_PALETTE], x, y, 0, 0);
    const float scale = bc_scale_of(window);
    const LPARAM at = MAKELPARAM((short)lroundf(x * scale), (short)lroundf(y * scale));
    PostMessageW(window, control ? WM_LBUTTONDOWN : WM_RBUTTONDOWN, control ? MK_LBUTTON | MK_CONTROL : MK_RBUTTON, at);
    PostMessageW(window, control ? WM_LBUTTONUP : WM_RBUTTONUP, control ? MK_CONTROL : 0, at);
}

// --- Where it is

// Its lower left corner in points, counted from the bottom as Blood's layout does: y is below 0 for what is under the top of
// the first display.
float bloodcast_palette_x(void) {
    RECT r;
    HWND window = bc_palette();
    return window && GetWindowRect(window, &r) ? (float)r.left / bc_scale_of(window) : 0;
}

float bloodcast_palette_y(void) {
    RECT r;
    HWND window = bc_palette();
    return window && GetWindowRect(window, &r) ? -(float)r.bottom / bc_scale_of(window) : 0;
}

// How tall the palette shows itself, from its upper edge. Blood goes on drawing all of it. This is called right before it gets
// its place, so a hidden one also goes to the display with the pointer: Blood counts in that one's pixels then.
void bloodcast_palette_tall(float tall) {
    HWND window = watched(TURN_PALETTE);
    RECT r;
    POINT at;
    if (!window || !(tall > 0)) return;
    if (!IsWindowVisible(window) && !bc_opening_stage() && GetCursorPos(&at)) {
        HMONITOR on = MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info = { .cbSize = sizeof info };
        if (on != MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) && GetMonitorInfoW(on, &info))
            SetWindowPos(window, NULL, info.rcWork.left, info.rcWork.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (!GetWindowRect(window, &r)) return;
    static int cut;
    int high = (int)lroundf(tall * bc_scale_of(window));
    if (high >= r.bottom - r.top) high = 0;
    if (high == cut) return;
    cut = high;
    // The system owns the region from here on.
    SetWindowRgn(window, high ? CreateRectRgn(0, 0, r.right - r.left, high) : NULL, TRUE);
}

// --- What it is made of

static bool clear_backdrop;

static bool setting(const wchar_t *key, const wchar_t *name, DWORD usual) {
    DWORD is = usual, size = sizeof is;
    return RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, NULL, &is, &size) == ERROR_SUCCESS ? is != 0 : usual != 0;
}

// Windows 11 blurs what is behind a window from 22H2 on. Before, no documented call does, and the palette is plain.
static void look_through(HWND window) {
    enum { CORNERS = 33, BACKDROP = 38, ROUND = 2, NONE = 1, ACRYLIC = 3 };
    HIGHCONTRASTW contrast = { .cbSize = sizeof contrast };
    const bool flat = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof contrast, &contrast, 0) && contrast.dwFlags & HCF_HIGHCONTRASTON;
    const bool wanted = !flat && setting(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"EnableTransparency", 1);
    int kind = wanted ? ACRYLIC : NONE, corners = ROUND;
    bool there = SUCCEEDED(DwmSetWindowAttribute(window, BACKDROP, &kind, sizeof kind)) && wanted;
    MARGINS all = there ? (MARGINS){ -1, -1, -1, -1 } : (MARGINS){};
    if (there) there = SUCCEEDED(DwmExtendFrameIntoClientArea(window, &all));
    else if (clear_backdrop) DwmExtendFrameIntoClientArea(window, &all);
    if (there) DwmSetWindowAttribute(window, CORNERS, &corners, sizeof corners);
    clear_backdrop = there;
}

// Returns 2 when the system blurs what is behind the palette, and only a shade goes over that. Without it the palette paints all.
// Of `edge` only the films need to know where the list fades.
uint64_t bloodcast_glass_sync(float scrim_alpha, float fade_h, const float *edge, size_t edges, const float *rects, size_t count) {
    (void)scrim_alpha, (void)rects, (void)count;
    if (edges >= 3) bc_palette_fade = (PaletteFade){ edge[0], edge[1], edge[2], fade_h };
    return watched(TURN_PALETTE) && clear_backdrop ? 2 : 0;
}

// --- Among other windows

void bc_palette_level(void) {
    HWND window = bc_palette();
    if (window) SetWindowPos(window, plain && !bc_opening_stage() ? HWND_NOTOPMOST : HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

// Whether the palette is a window like any other, for the setup: with a button in the taskbar, and not above all others.
void bloodcast_palette_plain(uint64_t on) {
    HWND window = watched(TURN_PALETTE);
    if (!window) return;
    plain = on;
    LONG_PTR was = GetWindowLongPtrW(window, GWL_EXSTYLE), style = on ? (was & ~WS_EX_TOOLWINDOW) | WS_EX_APPWINDOW : (was & ~WS_EX_APPWINDOW) | WS_EX_TOOLWINDOW;
    if (style != was) SetWindowLongPtrW(window, GWL_EXSTYLE, style);
    bc_palette_level();
    // The taskbar looks at that only when a window is shown.
    ITaskbarList *bar = NULL;
    if (style == was || !IsWindowVisible(window) || FAILED(CoCreateInstance(&CLSID_TaskbarList, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskbarList, (void **)&bar))) return;
    if (SUCCEEDED(ITaskbarList_HrInit(bar))) {
        if (on) ITaskbarList_AddTab(bar, window);
        else ITaskbarList_DeleteTab(bar, window);
    }
    ITaskbarList_Release(bar);
}

// Moves the settings window that was just pressed along with the pointer, until it is let go.
void bloodcast_drag_window(void) {
    HWND window = watched(TURN_SETTINGS);
    if (!window || !(GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000)) return;
    ReleaseCapture();
    PostMessageW(window, WM_SYSCOMMAND, SC_MOVE | HTCAPTION, 0);
}

// Whether there is a settings window that can go to the taskbar. It does so `now`.
uint64_t bloodcast_fold_window(uint64_t now) {
    HWND window = watched(TURN_SETTINGS);
    if (!window) return 0;
    if (now) ShowWindow(window, SW_MINIMIZE);
    return 1;
}

// --- The menu of the tray icon, for the self-check

__attribute__((weak)) uint64_t bc_tray_press(uint64_t row) { (void)row; return 0; }
__attribute__((weak)) uint64_t bc_tray_state(void) { return 0; }

uint64_t bloodcast_menu_press(uint64_t row) { return bc_tray_press(row); }

static BOOL CALLBACK in_taskbar(HWND window, LPARAM out) {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (process != GetCurrentProcessId() || !IsWindowVisible(window) || !(style & WS_EX_APPWINDOW || (!(style & WS_EX_TOOLWINDOW) && !GetWindow(window, GW_OWNER)))) return TRUE;
    *(bool *)out = true;
    return FALSE;
}

// 1 the icon is there, 2 its menu has its rows, 4 Bloodcast has a button in the taskbar, 8 it is the app in front.
uint64_t bloodcast_menu_state(void) {
    bool there = false;
    DWORD front = 0;
    EnumWindows(in_taskbar, (LPARAM)&there);
    GetWindowThreadProcessId(GetForegroundWindow(), &front);
    return (bc_tray_state() & 3) | (there ? 4 : 0) | (front == GetCurrentProcessId() ? 8 : 0);
}

// --- Permissions

// Opens the page of a permission: 2 the whole disk, 4 the clipboard. No window of Windows' settings lets another app lead through
// it, and neither permission keeps an app like this one out.
void bloodcast_allow(uint64_t what) {
    const wchar_t *page = what == 2 ? L"ms-settings:privacy-broadfilesystemaccess" : what == 4 ? L"ms-settings:clipboard" : NULL;
    if (page) ShellExecuteW(NULL, L"open", page, NULL, NULL, SW_SHOWNORMAL);
}
