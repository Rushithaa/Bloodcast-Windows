#include "host.h"

wchar_t *bc_wide(const void *text, size_t len) {
    if (len > INT_MAX / 2) return NULL;
    int n = len ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, (int)len, NULL, 0) : 0;
    if (len && !n) return NULL;
    wchar_t *out = calloc((size_t)n + 1, sizeof *out);
    if (out && n) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, (int)len, out, n);
    return out;
}

wchar_t *bc_wide_path(const void *text, size_t len) {
    wchar_t *out = bc_wide(text, len);
    for (wchar_t *c = out; c && *c; c++) if (*c == L'/') *c = L'\\';
    return out;
}

char *bc_utf8(const wchar_t *text, size_t *len) {
    if (len) *len = 0;
    int n = text ? WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL) : 0;
    char *out = calloc((size_t)n + 1, 1);
    if (out && n) {
        WideCharToMultiByte(CP_UTF8, 0, text, -1, out, n, NULL, NULL);
        if (len) *len = (size_t)n - 1;
    }
    return out;
}

char *bc_utf8_path(const wchar_t *text, size_t *len) {
    char *out = bc_utf8(text, len);
    for (char *c = out; c && *c; c++) if (*c == '\\') *c = '/';
    return out;
}

uint64_t bc_give(const void *text, size_t len, uint8_t *out, size_t cap) {
    if (len && len <= cap) memcpy(out, text, len);
    return len;
}

static BOOL CALLBACK is_palette(HWND window, LPARAM out) {
    DWORD process = 0;
    wchar_t title[32];
    GetWindowThreadProcessId(window, &process);
    // GetWindowTextW would wait for the thread of the window, which may itself wait for the one that asks.
    if (process != GetCurrentProcessId() || InternalGetWindowText(window, title, 32) == 0 || wcscmp(title, L"Bloodcast") != 0) return TRUE;
    *(HWND *)out = window;
    return FALSE;
}

HWND bc_palette(void) {
    static HWND known;
    if (known && IsWindow(known)) return known;
    known = NULL;
    EnumWindows(is_palette, (LPARAM)&known);
    return known;
}
