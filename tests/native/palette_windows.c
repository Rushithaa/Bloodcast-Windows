// The palette's window on Windows: what is pressed in it, where it is, how it stands among the others, and the opening. It makes
// a window of its own where Blood's would be. tests/native/palette_windows.sh builds and runs it. With `opening` it only plays that.
#include <stdio.h>
#include <math.h>
#include <shlobj.h>
#include "../../native/windows/palette.h"

int64_t bloodcast_right_click(void);
uint64_t bloodcast_grab_palette(void), bloodcast_holds_palette(void), bloodcast_fold_window(uint64_t), bloodcast_menu_press(uint64_t), bloodcast_menu_state(void);
void bloodcast_right_press(float, float, uint64_t), bloodcast_palette_tall(float), bloodcast_palette_plain(uint64_t), bloodcast_drag_window(void), bloodcast_nudge(void), bloodcast_turn_back(void), bloodcast_opening_leaves(void);
float bloodcast_palette_x(void), bloodcast_palette_y(void);
uint64_t bloodcast_glass_sync(float, float, const float *, size_t, const float *, size_t);
void bloodcast_turn_frame(uint64_t, float, const float *, size_t, const void *, size_t, const void *, size_t, const void *, size_t, const void *, size_t, const void *, size_t, const void *, size_t);
uint64_t bloodcast_opening(uint64_t, float, float, const uint8_t *, size_t);

static int bad;
static void expect(bool ok, const char *what) { if (!ok) bad++; printf("%s %s\n", ok ? "ok  " : "FAIL", what); fflush(stdout); }

static struct { int downs, ups, rights; LPARAM down; } heard;

static LRESULT CALLBACK blood(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_LBUTTONDOWN) heard.downs++, heard.down = lp, SetCapture(window);
    if (msg == WM_LBUTTONUP) heard.ups++, ReleaseCapture();
    if (msg == WM_RBUTTONDOWN) heard.rights++;
    return DefWindowProcW(window, msg, wp, lp);
}

static void turn(int ms) {
    const ULONGLONG until = GetTickCount64() + (ULONGLONG)ms;
    do {
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) TranslateMessage(&m), DispatchMessageW(&m);
        Sleep(5);
    } while (GetTickCount64() < until);
}

static LPARAM at(HWND window, float x, float y) { const float s = bc_scale_of(window); return MAKELPARAM((int)lroundf(x * s), (int)lroundf(y * s)); }

static void press(HWND window, float x, float y) { SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, at(window, x, y)); }
static void let_go(HWND window, float x, float y) { SendMessageW(window, WM_LBUTTONUP, 0, at(window, x, y)); }

static void clicks(HWND palette) {
    expect(bloodcast_right_click() == -1, "nothing was right-clicked at first");
    bloodcast_right_press(300, 120, 0);
    turn(50);
    expect(bloodcast_right_click() == 300 * 65536 + 120, "a right click is heard where it was");
    expect(bloodcast_right_click() == -1, "and once only");
    expect(heard.rights == 0, "and not by Blood");
    bloodcast_right_press(20, 30, 1);
    turn(50);
    expect(bloodcast_right_click() == -1 && heard.downs == 1, "Control and the left button are no right click on Windows");
    Sleep(GetDoubleClickTime() + 20);

    POINT was;
    RECT from, to;
    GetCursorPos(&was);
    GetWindowRect(palette, &from);
    expect(bloodcast_grab_palette() == 0, "nobody holds it");
    press(palette, 200, 30);
    expect(bloodcast_holds_palette() == 1, "it is held while the button is down");
    SetCursorPos(from.left + 200, from.top + 30);
    expect(bloodcast_grab_palette() == 1, "it can be dragged");
    SetCursorPos(from.left + 201, from.top + 31);
    SendMessageW(palette, WM_MOUSEMOVE, MK_LBUTTON, at(palette, 201, 31));
    GetWindowRect(palette, &to);
    expect(EqualRect(&from, &to), "a hand that trembles leaves it where it is");
    SetCursorPos(from.left + 260, from.top + 75);
    SendMessageW(palette, WM_MOUSEMOVE, MK_LBUTTON, at(palette, 260, 75));
    GetWindowRect(palette, &to);
    expect(abs(to.left - from.left - 60) <= 1 && abs(to.top - from.top - 45) <= 1, "it goes along with the pointer");
    const float s = bc_scale_of(palette);
    expect(fabsf(bloodcast_palette_x() * s - (float)to.left) < 1 && fabsf(bloodcast_palette_y() * s + (float)to.bottom) < 1, "and says where it is, from the bottom up");
    let_go(palette, 200, 30);
    expect(bloodcast_holds_palette() == 0 && bloodcast_grab_palette() == 0, "until it is let go");
    Sleep(GetDoubleClickTime() + 20);
    press(palette, 200, 30), bloodcast_grab_palette(), let_go(palette, 200, 30), press(palette, 201, 30);
    expect(bloodcast_grab_palette() == 2, "a double click is told from that");
    let_go(palette, 201, 30);
    SetWindowPos(palette, NULL, from.left, from.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    SetCursorPos(was.x, was.y);
}

static void place(HWND palette) {
    RECT full, r;
    GetWindowRect(palette, &full);
    bloodcast_palette_tall(60);
    HRGN cut = CreateRectRgn(0, 0, 0, 0);
    GetWindowRgn(palette, cut);
    GetRgnBox(cut, &r);
    expect(r.bottom == (LONG)lroundf(60 * bc_scale_of(palette)) && r.right == full.right - full.left, "folded, only the top of it shows");
    expect(WindowFromPoint((POINT){ full.left + 100, full.bottom - 20 }) != palette, "and the rest is not in the way");
    bloodcast_palette_tall(500);
    expect(GetWindowRgn(palette, cut) == ERROR, "unfolded, all of it does");
    DeleteObject(cut);
    bloodcast_palette_tall(0);
}

static void stands(HWND palette) {
    #define STYLE GetWindowLongPtrW(palette, GWL_EXSTYLE)
    bloodcast_palette_plain(0);
    expect(STYLE & WS_EX_TOPMOST && STYLE & WS_EX_TOOLWINDOW, "the search is above all, and not in the taskbar");
    expect(!(bloodcast_menu_state() & 4), "which is known");
    bloodcast_palette_plain(1);
    turn(50);
    expect(!(STYLE & WS_EX_TOPMOST) && STYLE & WS_EX_APPWINDOW && !(STYLE & WS_EX_TOOLWINDOW), "the setup is a window like any other");
    expect(bloodcast_menu_state() & 4, "with a button in the taskbar");
    bloodcast_palette_plain(0);
    const float edge[] = { 56, 20, 22 };
    const uint64_t glass = bloodcast_glass_sync(0.8f, 44, edge, 3, NULL, 0);
    printf("     the system %s\n", glass == 2 ? "blurs what is behind" : "blurs nothing here, and the palette is solid");
    expect(glass == 0 || glass == 2, "there is a blur or none");
    expect(bc_palette_fade.head == 56 && bc_palette_fade.top == 20 && bc_palette_fade.gone == 22 && bc_palette_fade.whole == 44, "the films know where the list fades");
    bloodcast_nudge();
    expect(bloodcast_menu_press(0) == 0, "without a tray icon there is no row to press");
}

static void folds(HINSTANCE in) {
    expect(bloodcast_fold_window(0) == 0, "there are no settings to fold yet");
    HWND settings = CreateWindowExW(0, L"BloodUiWindowClass", L"Settings", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 400, 300, NULL, NULL, in, NULL);
    expect(bloodcast_fold_window(0) == 1 && !IsIconic(settings), "settings that are there can be folded");
    expect(bloodcast_fold_window(1) == 1 && IsIconic(settings), "and are");
    bloodcast_drag_window();
    turn(50);
    DestroyWindow(settings);
}

static void turns(HWND palette) {
    _Alignas(16) float quad[20] = { 10, 20, 100, 30, 0, 0, 200, 200 }, kept[20], image[16] = { 5, 5, 40, 40 }, run[16] = { 10, 20, 100, 60 };
    memcpy(kept, quad, sizeof kept);
    bloodcast_turn_frame(0, 760, NULL, 0, quad, 1, NULL, 0, run, 1, NULL, 0, image, 1, NULL, 0);
    expect(quad[0] == 650 && quad[1] == 20 && quad[4] == 560, "a frame is turned round as in a mirror");
    expect(image[0] == 715 && bc_palette_turned(), "pictures change places");
    bloodcast_right_press(300, 120, 0);
    turn(50);
    expect(bloodcast_right_click() == 300 * 65536 + 120, "and the pointer with them");
    bloodcast_turn_back();
    expect(!memcmp(quad, kept, sizeof kept) && image[0] == 5, "and back again");
    bloodcast_turn_frame(0, 0, NULL, 0, quad, 1, NULL, 0, NULL, 0, NULL, 0, NULL, 0, NULL, 0);
    bloodcast_turn_back();
    expect(!memcmp(quad, kept, sizeof kept) && !bc_palette_turned(), "from left to right nothing is turned");
    (void)palette;
}

static DWORD WINAPI enough(void *ms) {
    Sleep((DWORD)(uintptr_t)ms);
    HWND stage = FindWindowW(L"BloodcastOpening", NULL);
    if (stage) PostMessageW(stage, WM_KEYDOWN, VK_SPACE, 0), PostMessageW(stage, WM_KEYUP, VK_SPACE, (LPARAM)0xC0000001);
    return 0;
}

static void plays(HWND palette, bool whole) {
    static const char text[] = "name\tBloodcast\nhint\tSearch for apps and commands\nask\ttime in tokyo\nlist\tCalculator\ttime in tokyo\n"
        "row\t1\t16\t16777215\t21:03\tCopy Answer\tclock\nask\ttimer 10m\nlist\tTimers\t\nrow\t1\t16\t16777215\tTimer for 10 minutes\tStart\ttimer\n";
    ShowWindow(palette, SW_HIDE);
    if (!whole) CloseHandle(CreateThread(NULL, 0, enough, (void *)(uintptr_t)1500, 0, NULL));
    const ULONGLONG from = GetTickCount64();
    const uint64_t is = bloodcast_opening(0, 0, 0, (const uint8_t *)text, strlen(text));
    const double took = (double)(GetTickCount64() - from) / 1000;
    printf("     the opening: %llu after %.1f s\n", (unsigned long long)is, took);
    if (whole) expect(is == 1 && took > 7, "the opening plays to its end");
    else expect(is == 2 && took < 5, "a key ends the opening");
    expect(IsWindow(bc_opening_stage()), "its last picture stays");
    ShowWindow(palette, SW_SHOW);
    bloodcast_opening_leaves();
    turn(3000);
    expect(!bc_opening_stage() && !FindWindowW(L"BloodcastOpening", NULL), "until the search is there");
}

int main(int count, char **words) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    HINSTANCE in = GetModuleHandleW(NULL);
    const WNDCLASSEXW kind = { .cbSize = sizeof kind, .lpfnWndProc = blood, .hInstance = in, .lpszClassName = L"BloodUiWindowClass", .hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH) };
    RegisterClassExW(&kind);
    const float s = (float)GetDpiForSystem() / 96;
    HWND palette = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kind.lpszClassName, L"Bloodcast", WS_POPUP, (int)((float)GetSystemMetrics(SM_CXSCREEN) - 760 * s) / 2, 120, (int)(760 * s), (int)(500 * s), NULL, NULL, in, NULL);
    if (count > 1 && !strcmp(words[1], "opening")) return plays(palette, true), bad != 0;
    ShowWindow(palette, SW_SHOW);
    turn(100);
    expect(bc_palette() == palette, "the palette is found");
    clicks(palette);
    place(palette);
    stands(palette);
    folds(in);
    turns(palette);
    plays(palette, false);
    printf(bad ? "%d failed\n" : "all is well\n", bad);
    return bad != 0;
}
