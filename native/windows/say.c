// What Bloodcast says: a few words or a large text on the screen, and to a screen reader.
#define _CRT_SECURE_NO_WARNINGS
#include "say.h"
#include "../told.h"
#include <ctype.h>
#include <math.h>
#include <mmsystem.h>
#include <shobjidl.h>
// Without its constants, which two files of one program would then both have.
#define __UIA_OtherConstants_MODULE_DEFINED__
#include <uiautomationcore.h>
#include <uiautomationcoreapi.h>

#define SAID_CLASS L"BloodcastSaid"

enum { WM_LARGE = WM_APP + 2 };
enum { TIMER_SAID = 2 };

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
    float scale = (float)bc_pointed_dpi(&monitor) / USER_DEFAULT_SCREEN_DPI;
    MONITORINFO about = { .cbSize = sizeof about };
    HDC screen = GetDC(NULL), on = CreateCompatibleDC(screen);
    static bool known;
    if (!known) {
        WNDCLASSEXW kind = { .cbSize = sizeof kind, .lpfnWndProc = said_hears, .hInstance = GetModuleHandleW(NULL), .lpszClassName = SAID_CLASS };
        known = RegisterClassExW(&kind) != 0;
    }
    if (!text || !*text || !on || !GetMonitorInfoW(monitor, &about)) goto out;
    int room_w = about.rcWork.right - about.rcWork.left, room_h = about.rcWork.bottom - about.rcWork.top;
    UINT how = DT_CENTER | DT_NOPREFIX | DT_WORDBREAK | (bc_words_right() ? DT_RTLREADING : 0);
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
    char *text = bc_text(bytes, len);
    say_as(text, (uint32_t)told_ms(len, 2500), false);
    free(text);
}

// A timer is up: the same for longer, with a sound.
void bloodcast_ring(const uint8_t *bytes, size_t len) {
    char *text = bc_text(bytes, len);
    say_as(text, 10000, false);
    free(text);
    wchar_t sound[MAX_PATH + 32];
    UINT n = GetWindowsDirectoryW(sound, MAX_PATH);
    if (n && n < MAX_PATH) wcscat(sound, L"\\Media\\Alarm01.wav");
    if (!n || n >= MAX_PATH || GetFileAttributesW(sound) == INVALID_FILE_ATTRIBUTES || !PlaySoundW(sound, NULL, SND_FILENAME | SND_ASYNC | SND_NODEFAULT)) PlaySoundW(L"SystemExclamation", NULL, SND_ALIAS | SND_ASYNC);
}

// Shows `text` as large as it fits on the display with the pointer, until a key, a click or another window.
void bloodcast_show_large(const uint8_t *bytes, size_t len) {
    while (len && isspace(bytes[len - 1])) len--;
    while (len && isspace(*bytes)) bytes++, len--;
    if (len > 8000) for (len = 8000; len && (bytes[len] & 0xC0) == 0x80;) len--;
    char *text = bc_text(bytes, len);
    say_as(text, 0, true);
    free(text);
}

// The palette is about to be shown, which tells the same.
void bloodcast_arrive(void) { hush(); }

// --- What a screen reader says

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
