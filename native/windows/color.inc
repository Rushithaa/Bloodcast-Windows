// Picking a color from the screen. Part of net.c.

// --- A color from the screen

// A still picture of all displays lies over them, with a magnifier on it, until one of its pixels is chosen. So no other app gets the
// click, and nothing moves away under it.
enum { GAVE_UP = -1, NOTHING_NEW = -2 };
// The magnifier shows so many pixels across, each so large, in a circle.
enum { SEEN = 15, CELL = 9, RIM = 4, AWAY = 22 };
static bool picking;
static int64_t picked = NOTHING_NEW;

typedef struct {
    HDC shot, lens;
    HBITMAP shot_map, lens_map;
    uint32_t *shot_px, *lens_px;
    int left, top, wide, tall;
    int cell, across, line, away;
    // Where the pointer is in the picture, and where the magnifier was drawn.
    int x, y;
    RECT shown;
    bool active;
    int64_t rgb;
} Picker;

static void chosen(void *rgb) {
    picking = false;
    picked = (intptr_t)rgb;
}

static HDC canvas(HBITMAP *map, uint32_t **px, int wide, int tall) {
    BITMAPINFO how = { .bmiHeader = { .biSize = sizeof(BITMAPINFOHEADER), .biWidth = wide, .biHeight = -tall, .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB } };
    HDC dc = CreateCompatibleDC(NULL);
    *map = dc ? CreateDIBSection(NULL, &how, DIB_RGB_COLORS, (void **)px, NULL, 0) : NULL;
    if (*map) SelectObject(dc, *map);
    return dc;
}

static uint32_t pixel_at(const Picker *p, int x, int y) { return x < 0 || y < 0 || x >= p->wide || y >= p->tall ? 0 : p->shot_px[(size_t)y * (size_t)p->wide + (size_t)x] & 0xffffff; }

// The magnifier goes to the other side of the pointer where the screen ends.
static RECT lens_place(const Picker *p) {
    MONITORINFO on = { .cbSize = sizeof on };
    GetMonitorInfoW(MonitorFromPoint((POINT){ p->x + p->left, p->y + p->top }, MONITOR_DEFAULTTONEAREST), &on);
    int x = p->x + p->away, y = p->y + p->away;
    if (x + p->across > on.rcMonitor.right - p->left) x = p->x - p->away - p->across;
    if (y + p->across > on.rcMonitor.bottom - p->top) y = p->y - p->away - p->across;
    return (RECT){ x, y, x + p->across, y + p->across };
}

static void draw_lens(Picker *p) {
    int across = p->across, cell = p->cell, line = p->line, first = SEEN / 2 * cell, last = first + cell - 1;
    double middle = (across - 1) / 2.0;
    for (int row = 0; row < across; row++) for (int col = 0; col < across; col++) {
        double off = __builtin_sqrt((row - middle) * (row - middle) + (col - middle) * (col - middle));
        // The one that a click takes has a frame, black inside white, that shows on every color.
        bool in = row >= first - line && row <= last + line && col >= first - line && col <= last + line, edge = row < first || row > last || col < first || col > last;
        bool inner = !edge && (row < first + line || row > last - line || col < first + line || col > last - line);
        // A white rim, and a grey line around it for when all is white.
        p->lens_px[row * across + col] = off > across / 2.0 ? pixel_at(p, p->shown.left + col, p->shown.top + row) : off > across / 2.0 - line ? 0x8e8e93 : off > across / 2.0 - RIM * line || (in && edge) ? 0xffffff : inner ? 0
            : pixel_at(p, p->x + col / cell - SEEN / 2, p->y + row / cell - SEEN / 2);
    }
}

static void follow(HWND window, Picker *p, int x, int y) {
    p->x = x < 0 ? 0 : x >= p->wide ? p->wide - 1 : x;
    p->y = y < 0 ? 0 : y >= p->tall ? p->tall - 1 : y;
    InvalidateRect(window, &p->shown, FALSE);
    p->shown = lens_place(p);
    InvalidateRect(window, &p->shown, FALSE);
}

static void take(HWND window, Picker *p, bool it) {
    p->rgb = it ? (int64_t)pixel_at(p, p->x, p->y) : GAVE_UP;
    DestroyWindow(window);
}

static LRESULT CALLBACK picker_does(HWND window, UINT message, WPARAM w, LPARAM l) {
    Picker *p = (Picker *)GetWindowLongPtrW(window, GWLP_USERDATA);
    if (!p) return DefWindowProcW(window, message, w, l);
    int x = (short)LOWORD(l), y = (short)HIWORD(l);
    switch (message) {
        case WM_MOUSEMOVE: if (x != p->x || y != p->y) follow(window, p, x, y); return 0;
        case WM_LBUTTONDOWN: follow(window, p, x, y); take(window, p, true); return 0;
        case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_CLOSE: case WM_DISPLAYCHANGE: take(window, p, false); return 0;
        case WM_ACTIVATE:
            if (LOWORD(w)) p->active = true;
            else if (p->active) PostMessageW(window, WM_CLOSE, 0, 0);
            return 0;
        // The arrow keys move the pointer by one pixel, or ten with Shift, and Return takes the color.
        case WM_KEYDOWN: {
            int by = GetAsyncKeyState(VK_SHIFT) < 0 ? 10 : 1;
            int to_x = w == VK_LEFT ? -by : w == VK_RIGHT ? by : 0, to_y = w == VK_UP ? -by : w == VK_DOWN ? by : 0;
            if (w == VK_ESCAPE) take(window, p, false);
            else if (w == VK_RETURN || w == VK_SPACE) take(window, p, true);
            else if (to_x || to_y) { follow(window, p, p->x + to_x, p->y + to_y); SetCursorPos(p->x + p->left, p->y + p->top); }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT paint;
            HDC to = BeginPaint(window, &paint);
            RECT r = paint.rcPaint;
            draw_lens(p);
            GdiFlush();
            // Around the magnifier first, so that it does not flicker.
            ExcludeClipRect(to, p->shown.left, p->shown.top, p->shown.right, p->shown.bottom);
            BitBlt(to, r.left, r.top, r.right - r.left, r.bottom - r.top, p->shot, r.left, r.top, SRCCOPY);
            SelectClipRgn(to, NULL);
            BitBlt(to, p->shown.left, p->shown.top, p->across, p->across, p->lens, 0, 0, SRCCOPY);
            EndPaint(window, &paint);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        // It has the pixels of all displays as they are, whatever each of them scales by.
        case WM_DPICHANGED: return 0;
        case WM_DESTROY: SetWindowLongPtrW(window, GWLP_USERDATA, 0); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(window, message, w, l);
}

// Windows may leave the keyboard with the app that was behind the palette. Its keys come to the picker all the same, and to no other app.
static _Thread_local HWND picker_window;
static LRESULT CALLBACK picker_hears(int code, WPARAM message, LPARAM key) {
    WORD k = (WORD)((KBDLLHOOKSTRUCT *)key)->vkCode;
    bool ours = k == VK_ESCAPE || k == VK_RETURN || k == VK_SPACE || (k >= VK_LEFT && k <= VK_DOWN);
    if (code != HC_ACTION || !ours || (message != WM_KEYDOWN && message != WM_SYSKEYDOWN)) return CallNextHookEx(NULL, code, message, key);
    PostMessageW(picker_window, WM_KEYDOWN, k, 0);
    return 1;
}

static bool is_shown(HWND window) {
    DWORD cloaked = 0;
    return window && IsWindowVisible(window) && !IsIconic(window) && (FAILED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) || !cloaked);
}

static bool photograph(Picker *p) {
    p->left = GetSystemMetrics(SM_XVIRTUALSCREEN), p->top = GetSystemMetrics(SM_YVIRTUALSCREEN), p->wide = GetSystemMetrics(SM_CXVIRTUALSCREEN), p->tall = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    p->shot = canvas(&p->shot_map, &p->shot_px, p->wide, p->tall);
    p->lens = canvas(&p->lens_map, &p->lens_px, p->across, p->across);
    HDC screen = GetDC(NULL);
    bool ok = screen && p->shot_map && p->lens_map && BitBlt(p->shot, 0, 0, p->wide, p->tall, screen, p->left, p->top, SRCCOPY);
    if (screen) ReleaseDC(NULL, screen);
    GdiFlush();
    return ok;
}

static void *pick_work(void *palette) {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Picker p = { .rgb = GAVE_UP };
    double scale = GetDpiForSystem() / 96.0;
    p.cell = (int)(CELL * scale + 0.5), p.line = (int)(scale + 0.25), p.away = (int)(AWAY * scale), p.across = SEEN * p.cell;
    // The palette is on its way out, and no part of what is to be seen.
    for (int i = 0; i < 60 && is_shown(palette); i++) Sleep(10);
    DwmFlush(), DwmFlush();
    if (photograph(&p)) {
        WNDCLASSW kind = { .lpfnWndProc = picker_does, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"BloodcastPicker", .hCursor = LoadCursorW(NULL, IDC_CROSS) };
        RegisterClassW(&kind);
        HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kind.lpszClassName, L"", WS_POPUP, p.left, p.top, p.wide, p.tall, NULL, NULL, kind.hInstance, NULL);
        if (window) {
            POINT at;
            MSG m;
            GetCursorPos(&at);
            SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)&p);
            follow(window, &p, at.x - p.left, at.y - p.top);
            SetWindowPos(window, HWND_TOPMOST, p.left, p.top, p.wide, p.tall, SWP_SHOWWINDOW);
            SetForegroundWindow(window);
            picker_window = window;
            HHOOK keys = SetWindowsHookExW(WH_KEYBOARD_LL, picker_hears, NULL, 0);
            while (GetMessageW(&m, NULL, 0, 0) > 0) DispatchMessageW(&m);
            if (keys) UnhookWindowsHookEx(keys);
        }
    }
    if (p.shot) DeleteDC(p.shot);
    if (p.lens) DeleteDC(p.lens);
    if (p.shot_map) DeleteObject(p.shot_map);
    if (p.lens_map) DeleteObject(p.lens_map);
    on_main(chosen, (void *)(intptr_t)p.rgb);
    return NULL;
}

uint64_t bloodcast_pick_color(void) {
    if (!picking) picking = beside(pick_work, bc_palette());
    return picking;
}

// The color that was chosen since the last call as 0xRRGGBB, -1 when the user gave up, or -2.
int64_t bloodcast_picked_color(void) {
    hear();
    int64_t rgb = picked;
    picked = NOTHING_NEW;
    return rgb;
}
