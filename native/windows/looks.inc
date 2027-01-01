// The look of the desktop, and pictures of it and for it. Part of icons.c.

// --- Light or dark, and the accent color

typedef struct { BYTE a, r, g, b; } UiColor;
static const GUID k_ui_settings3 = { 0x03021BE4, 0x5254, 0x4781, { 0x81, 0x94, 0x51, 0x68, 0xF7, 0xD0, 0x6D, 0x7B } };
enum { UI_GET_COLOR = 6, UI_BACKGROUND = 0, UI_ACCENT = 5 };

static bool registry_number(const wchar_t *key, const wchar_t *name, DWORD *out) {
    DWORD size = sizeof *out;
    return RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, NULL, out, &size) == ERROR_SUCCESS;
}

// Whether the desktop is light, as 1 << 24, and its accent color below that as 0xRRGGBB, or 0 for one it does not say.
uint64_t bloodcast_desktop_colors(void) {
    static uint64_t is;
    static IInspectable *ui;
    listen();
    if (g_colors_known) return is;
    g_colors_known = g_ears != NULL;
    static bool tried;
    if (!tried) {
        tried = true;
        begin_com();
        IInspectable *any = NULL;
        HSTRING name = NULL;
        static const wchar_t kind[] = L"Windows.UI.ViewManagement.UISettings";
        if (SUCCEEDED(WindowsCreateString(kind, (UINT32)wcslen(kind), &name)) && SUCCEEDED(RoActivateInstance(name, &any))) IUnknown_QueryInterface((IUnknown *)any, &k_ui_settings3, (void **)&ui);
        WindowsDeleteString(name);
        DROP(any);
    }
    UiColor back = {}, accent = {};
    bool light = true;
    DWORD said = 1, mixed = 0;
    BOOL opaque;
    static const wchar_t themes[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
    if (ui && SUCCEEDED(CALL(ui, UI_GET_COLOR, (void *, int, UiColor *), UI_BACKGROUND, &back))) light = back.r * 3 + back.g * 6 + back.b > 1275;
    else if (registry_number(themes, L"AppsUseLightTheme", &said)) light = said;
    uint32_t color = 0;
    if (ui && SUCCEEDED(CALL(ui, UI_GET_COLOR, (void *, int, UiColor *), UI_ACCENT, &accent)) && accent.a) color = (uint32_t)accent.r << 16 | (uint32_t)accent.g << 8 | accent.b;
    else if (SUCCEEDED(DwmGetColorizationColor(&mixed, &opaque))) color = mixed & 0xFFFFFF;
    return is = (light ? 1u << 24 : 0) | color;
}

static BOOL CALLBACK dress_window(HWND window, LPARAM dark) {
    static const wchar_t worn[] = L"BloodcastDark";
    if (window == g_ears || (intptr_t)GetPropW(window, worn) == dark + 1) return TRUE;
    const BOOL on = dark != 0;
    // Before Windows 10 20H1 it had another number.
    if (FAILED(DwmSetWindowAttribute(window, 20, &on, sizeof on))) DwmSetWindowAttribute(window, 19, &on, sizeof on);
    SetPropW(window, worn, (HANDLE)(intptr_t)(dark + 1));
    return TRUE;
}

// Gives the frames of our windows the look `how`: 0 is the desktop's, 1 light and 2 dark. What is in them Blood draws. Returns 1 when the
// desktop is light, whatever the user chose here, as on Linux: see `pane_light`.
uint64_t bloodcast_appear(uint64_t how) {
    const uint64_t light = bloodcast_desktop_colors() >> 24;
    EnumThreadWindows(GetCurrentThreadId(), dress_window, how == 2 || (how == 0 && !light));
    return light;
}

// --- The background of the desktop

// What ../wallpaper.h says, which is for the other systems.
enum { WALLPAPERS_KEPT = 8, WALLPAPER_LIMIT = 64 << 20 };
enum { WALLPAPER_MISSING = 0, WALLPAPER_SET = 1, WALLPAPER_TOO_LARGE = 2, WALLPAPER_UNWRITTEN = 3, WALLPAPER_REFUSED = 4 };

static bool write_file(const wchar_t *path, const uint8_t *bytes, size_t len) {
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const bool ok = WriteFile(file, bytes, (DWORD)len, &put, NULL) && put == len;
    CloseHandle(file);
    if (!ok) DeleteFileW(path);
    return ok;
}

// How large a picture is, or nothing when Windows can't read it.
static bool picture_size(const uint8_t *bytes, size_t len, UINT *w, UINT *h) {
    IWICImagingFactory *f = wic();
    IWICStream *stream = NULL;
    IWICBitmapDecoder *d = f ? decoder_of(f, NULL, bytes, len, &stream) : NULL;
    IWICBitmapFrameDecode *frame = d ? frame_of(d) : NULL;
    const bool ok = frame && SUCCEEDED(IWICBitmapFrameDecode_GetSize(frame, w, h)) && *w && *h;
    DROP(frame), DROP(d), DROP(stream), DROP(f);
    return ok;
}

static bool write_as_png(const wchar_t *path, const uint8_t *bytes, size_t len, UINT w, UINT h) {
    const Box b = { .w = w, .h = h, .grow = 1, .scale = 1 };
    uint8_t *px = calloc(1, room_of(&b));
    uint32_t dw, dh;
    const bool ok = px && draw_picture(NULL, bytes, len, 120e6, &b, px, &dw, &dh);
    for (size_t i = 0; ok && i < (size_t)w * h; i++) { const uint8_t r = px[i * 4]; px[i * 4] = px[i * 4 + 2], px[i * 4 + 2] = r; }
    const bool put = ok && write_png(path, px, w, h, true);
    if (!put) DeleteFileW(path);
    free(px);
    return put;
}

static int by_name(const void *a, const void *b) { return wcscmp(a, b); }

// Only the last ones stay. Their names begin with their time.
static void tidy_wallpapers(const wchar_t *folder) {
    wchar_t path[MAX_PATH * 2], (*all)[64] = calloc(256, sizeof *all);
    size_t count = 0;
    WIN32_FIND_DATAW one;
    swprintf(path, MAX_PATH * 2, L"%ls\\wallpaper-*", folder);
    HANDLE each = all ? FindFirstFileW(path, &one) : INVALID_HANDLE_VALUE;
    for (BOOL more = each != INVALID_HANDLE_VALUE; more && count < 256; more = FindNextFileW(each, &one)) if (wcslen(one.cFileName) < 64) wcscpy(all[count++], one.cFileName);
    if (each != INVALID_HANDLE_VALUE) FindClose(each);
    if (all) qsort(all, count, sizeof *all, by_name);
    for (size_t i = 0; i + WALLPAPERS_KEPT < count; i++) {
        swprintf(path, MAX_PATH * 2, L"%ls\\%ls", folder, all[i]);
        DeleteFileW(path);
    }
    free(all);
}

static bool show_wallpaper(const wchar_t *path) {
    IDesktopWallpaper *desk = NULL;
    begin_com();
    if (SUCCEEDED(CoCreateInstance(&CLSID_DesktopWallpaper, NULL, CLSCTX_ALL, &IID_IDesktopWallpaper, (void **)&desk))) {
        const bool set = SUCCEEDED(IDesktopWallpaper_SetWallpaper(desk, NULL, path));
        if (set) IDesktopWallpaper_SetPosition(desk, DWPOS_FILL), IDesktopWallpaper_Enable(desk, TRUE);
        DROP(desk);
        if (set) return true;
    }
    return SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (void *)path, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
}

// Makes the picture `name` that an extension keeps the background of all displays. Bloodcast keeps a copy in `folder`, as the extension
// may be gone at the next start. Returns what became of it.
uint64_t bloodcast_wallpaper(const uint8_t *name, size_t len, const uint8_t *folder, size_t folder_len) {
    static const char *const ends[] = { "jpg", "jpeg", "png", "gif", "tiff", "heic", "webp" };
    char *from = text_of(name, len);
    const char *dot = strrchr(from, '.');
    int end = -1;
    for (int i = 0; dot && i < 7; i++) if (!_stricmp(dot + 1, ends[i])) end = i;
    HANDLE file = end >= 0 ? open_kept(from) : INVALID_HANDLE_VALUE;
    free(from);
    if (file == INVALID_HANDLE_VALUE) return WALLPAPER_MISSING;
    size_t size = 0;
    UINT w = 0, h = 0;
    uint8_t *bytes = read_all(file, WALLPAPER_LIMIT, &size);
    CloseHandle(file);
    wchar_t *to = bc_wide_path(folder, folder_len), path[MAX_PATH];
    uint64_t is = WALLPAPER_MISSING;
    if (bytes && to && picture_size(bytes, size, &w, &h)) {
        // The desktop unpacks it after each start.
        if (!dots_fit(w, h, 8)) is = WALLPAPER_TOO_LARGE;
        else {
            FILETIME now;
            GetSystemTimePreciseAsFileTime(&now);
            SHCreateDirectoryExW(NULL, to, NULL);
            // Not every Windows shows the last two kinds.
            const bool plain = end < 5;
            const int n = swprintf(path, MAX_PATH, L"%ls\\wallpaper-%020llu.%hs", to, as_number(now), plain ? ends[end] : "png");
            if (n <= 0 || n >= MAX_PATH || !(plain ? write_file(path, bytes, size) : write_as_png(path, bytes, size, w, h))) is = WALLPAPER_UNWRITTEN;
            else if (show_wallpaper(path)) is = WALLPAPER_SET, tidy_wallpapers(to);
            else is = WALLPAPER_REFUSED, DeleteFileW(path);
        }
    }
    free(bytes), free(to);
    return is;
}

// --- Pictures of our own windows, for the self-check

static BOOL CALLBACK other_window(HWND window, LPARAM out) {
    DWORD process = 0;
    wchar_t kind[64], own[64];
    HWND palette = bc_palette();
    GetWindowThreadProcessId(window, &process);
    if (process != GetCurrentProcessId() || window == palette || !IsWindowVisible(window) || GetWindow(window, GW_OWNER)) return TRUE;
    // What Blood opened is of the same kind as the palette.
    if (!palette || !GetClassNameW(window, kind, 64) || !GetClassNameW(palette, own, 64) || wcscmp(kind, own)) return TRUE;
    *(HWND *)out = window;
    return FALSE;
}

static bool nothing_covers(HWND window, RECT r) {
    for (int y = 1; y < 6; y++) for (int x = 1; x < 6; x++) {
        const POINT at = { r.left + (r.right - r.left) * x / 6, r.top + (r.bottom - r.top) * y / 6 };
        HWND there = WindowFromPoint(at);
        if (!there || (GetAncestor(there, GA_ROOT) != window && GetAncestor(there, GA_ROOTOWNER) != window)) return false;
    }
    return true;
}

// Saves the palette or the settings window as a PNG: as the display shows it, glass included, or as it draws itself when something else
// is in front of it. Returns 0 when that is not possible.
uint64_t bloodcast_photograph(uint64_t settings, const uint8_t *path, size_t len) {
    HWND window = NULL;
    if (settings) EnumWindows(other_window, (LPARAM)&window); else window = bc_palette();
    RECT r, whole;
    if (!window || !IsWindowVisible(window) || IsIconic(window) || !GetWindowRect(window, &whole)) return 0;
    // Without the room for its shadow.
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)) || r.right <= r.left) r = whole;
    DwmFlush();
    const int w = r.right - r.left, h = r.bottom - r.top, all_w = whole.right - whole.left, all_h = whole.bottom - whole.top;
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, max(w, all_w), max(h, all_h));
    HGDIOBJ was = SelectObject(dc, bitmap);
    int from_x = 0, from_y = 0;
    bool ok = nothing_covers(window, r) && BitBlt(dc, 0, 0, w, h, screen, r.left, r.top, SRCCOPY | CAPTUREBLT);
    // 2 has what was drawn by the graphics card too.
    if (!ok) ok = PrintWindow(window, dc, 2), from_x = r.left - whole.left, from_y = r.top - whole.top;
    GdiFlush();
    SelectObject(dc, was);
    UINT bw = 0, bh = 0;
    uint8_t *px = ok ? bitmap_pixels(bitmap, &bw, &bh) : NULL, *cut = px ? malloc((size_t)w * (size_t)h * 4) : NULL;
    if (cut && from_x >= 0 && from_y >= 0 && from_x + w <= (int)bw && from_y + h <= (int)bh) {
        for (int y = 0; y < h; y++) memcpy(cut + (size_t)y * (size_t)w * 4, px + ((size_t)(y + from_y) * bw + (size_t)from_x) * 4, (size_t)w * 4);
        wchar_t *to = bc_wide_path(path, len);
        ok = to && write_png(to, cut, (UINT)w, (UINT)h, true);
        free(to);
    } else ok = false;
    free(cut), free(px);
    DeleteObject(bitmap), DeleteDC(dc), ReleaseDC(NULL, screen);
    return ok;
}

// --- A large picture of a file above the palette, which keeps the keyboard, as Windows has no Quick Look

static HWND g_look;
static char *g_look_key;
static HBITMAP g_look_is;
static SIZE g_look_size;

static void no_look(void) {
    if (g_look_key) {
        AcquireSRWLockExclusive(&g_lock);
        Job *j = job_of(g_look_key);
        if (j) let_go(j);
        ReleaseSRWLockExclusive(&g_lock);
    }
    if (g_look_is) DeleteObject(g_look_is);
    free(g_look_key);
    g_look_key = NULL, g_look_is = NULL;
}

static LRESULT CALLBACK look_window(HWND window, UINT what, WPARAM w, LPARAM l) {
    if (what == WM_CLOSE) { ShowWindow(window, SW_HIDE); no_look(); return 0; }
    if (what == WM_ERASEBKGND) return 1;
    if (what != WM_PAINT) return DefWindowProcW(window, what, w, l);
    PAINTSTRUCT p;
    RECT r;
    HDC on = BeginPaint(window, &p);
    GetClientRect(window, &r);
    SetDCBrushColor(on, bloodcast_desktop_colors() >> 24 ? RGB(246, 246, 248) : RGB(30, 30, 32));
    FillRect(on, &r, GetStockObject(DC_BRUSH));
    if (g_look_is) {
        HDC from = CreateCompatibleDC(on);
        HGDIOBJ was = SelectObject(from, g_look_is);
        GdiAlphaBlend(on, (r.right - g_look_size.cx) / 2, (r.bottom - g_look_size.cy) / 2, g_look_size.cx, g_look_size.cy, from, 0, 0, g_look_size.cx, g_look_size.cy, (BLENDFUNCTION){ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA });
        SelectObject(from, was);
        DeleteDC(from);
    }
    EndPaint(window, &p);
    return 0;
}

// Takes the picture when it is there.
static void show_look(void) {
    if (!g_look_key || g_look_is) return;
    AcquireSRWLockExclusive(&g_lock);
    Job *j = job_of(g_look_key);
    if (j && j->done) {
        void *bits = NULL;
        g_look_size = (SIZE){ (LONG)j->box.w, (LONG)j->box.h };
        const BITMAPINFO how = { .bmiHeader = { .biSize = sizeof how.bmiHeader, .biWidth = g_look_size.cx, .biHeight = -g_look_size.cy, .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB } };
        if (j->rgba) g_look_is = CreateDIBSection(NULL, &how, DIB_RGB_COLORS, &bits, NULL, 0);
        for (size_t i = 0; g_look_is && i < room_of(&j->box); i += 4) {
            const uint8_t *p = j->rgba + i;
            uint8_t *q = (uint8_t *)bits + i;
            for (int k = 0; k < 3; k++) q[k] = (uint8_t)((p[2 - k] * p[3] + 127) / 255);
            q[3] = p[3];
        }
        let_go(j);
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (g_look_is) InvalidateRect(g_look, NULL, FALSE);
}

// Shows the file at `path` above the palette, which keeps the keyboard. An empty path closes it.
void bloodcast_look(const uint8_t *path, size_t len) {
    no_look();
    if (!len) { if (g_look) ShowWindow(g_look, SW_HIDE); return; }
    listen();
    if (!g_look) {
        const WNDCLASSEXW kind = { .cbSize = sizeof kind, .style = CS_HREDRAW | CS_VREDRAW, .lpfnWndProc = look_window, .hInstance = GetModuleHandleW(NULL), .hCursor = LoadCursorW(NULL, IDC_ARROW), .lpszClassName = L"BloodcastLook" };
        RegisterClassExW(&kind);
        g_look = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, kind.lpszClassName, L"", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME, 0, 0, 0, 0, NULL, NULL, kind.hInstance, NULL);
        if (!g_look) return;
    }
    char *name = text_of(path, len), *file = strrchr(name, '/');
    wchar_t *title = bc_wide(file ? file + 1 : name, strlen(file ? file + 1 : name));
    SetWindowTextW(g_look, title ? title : L"");
    free(title);
    MONITORINFO on = { .cbSize = sizeof on };
    GetMonitorInfoW(MonitorFromWindow(bc_palette(), MONITOR_DEFAULTTOPRIMARY), &on);
    const int room_w = on.rcWork.right - on.rcWork.left, room_h = on.rcWork.bottom - on.rcWork.top, w = room_w * 3 / 5, h = room_h * 7 / 10;
    SetWindowPos(g_look, HWND_TOPMOST, on.rcWork.left + (room_w - w) / 2, on.rcWork.top + (room_h - h) / 2, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    RECT inside;
    GetClientRect(g_look, &inside);
    const float scale = (float)GetDpiForWindow(g_look) / 96;
    const Box b = { .w = (uint32_t)max(64, inside.right - 32), .h = (uint32_t)max(64, inside.bottom - 32), .grow = scale, .scale = scale };
    g_look_key = malloc(len + 8);
    if (!g_look_key) abort();
    snprintf(g_look_key, len + 8, "look %s", name);
    AcquireSRWLockExclusive(&g_lock);
    begin_job(g_look_key, LOOK, FOR_PICTURES, b, name, NULL, 0);
    ReleaseSRWLockExclusive(&g_lock);
    free(name);
    InvalidateRect(g_look, NULL, FALSE);
}

// Whether it is on the display: 0 no, as the user can close it with its own button, 1 yes, or 2 yes, but another app is in front.
uint64_t bloodcast_looking(void) {
    if (!g_look || !IsWindowVisible(g_look)) return 0;
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId() ? 1 : 2;
}
