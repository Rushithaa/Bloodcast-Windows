// The short videos in What's New. Each has a still picture, which is its first frame: that is small and comes first, and is all
// there is until a click for who asked for less motion. Both come from the release on GitHub, once.
//
// Media Foundation decodes them, which Windows has unless it is an edition without media. Each lies over the palette in a window
// of its own that no click ever meets, and a thread beside it gets its files and its pictures ready.
#include "palette.h"
#include <math.h>
#include <shlobj.h>
#include <stdio.h>
#include <wincodec.h>
#include <winhttp.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

uint64_t bloodcast_open(uint64_t as_text, const uint8_t *what, size_t len);
uint64_t bloodcast_less_motion(void);

#define BEND 12.0f
#define PLAY 52.0f
#define MOST (4u << 20)
#define FILMS 8
// How long after no answer it asks again, in milliseconds.
#define AGAIN 30000
#define DROP(p) do { if (p) ((IUnknown *)(p))->lpVtbl->Release((IUnknown *)(p)); (p) = NULL; } while (0)

typedef struct {
    char *url;
    HWND window;
    float x, y, w, h, shown; // in points, of the palette
    bool seen, laid;
    int px_w, px_h;
    LONG refs; // one of the window's thread, and one of its own
    // What both threads use, under `lock`. `changed` is told of the first three.
    SRWLOCK lock;
    HANDLE changed;
    bool goes, wanted, gone;
    bool fresh;
    uint8_t *picture; // BGRA, premultiplied, or NULL before the first one
} Film;

static Film *films[FILMS];
// Nothing on this computer can play them. Then a click opens them in the browser.
static volatile LONG never;

bool bc_film_name(const char *url, char name[88], char release[88]) {
    static const char ours[] = "https://github.com/ChloeVPin/Bloodcast/releases/download/";
    static const char fine[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.";
    if (strncmp(url, ours, sizeof ours - 1)) return false;
    const char *from = url + sizeof ours - 1, *mid = strchr(from, '/');
    if (!mid) return false;
    size_t a = (size_t)(mid - from), b = strlen(++mid);
    if (!a || a > 80 || b < 5 || b > 80 || *from == '.' || *mid == '.' || strspn(from, fine) != a || strspn(mid, fine) != b || strcmp(mid + b - 4, ".mp4")) return false;
    snprintf(name, 88, "%.*s", (int)(b - 4), mid);
    snprintf(release, 88, "%.*s", (int)a, from);
    return true;
}

static char *text_of(const uint8_t *bytes, size_t len) {
    char *text = malloc(len + 1);
    if (text) memcpy(text, bytes, len), text[len] = 0;
    return text;
}

// Whether `url` is a film that can be shown here. Another one stays a link.
uint64_t bloodcast_film_known(const uint8_t *url, size_t len) {
    char *text = text_of(url, len), name[88], release[88];
    bool known = text && bc_film_name(text, name, release);
    free(text);
    return known;
}

static void let_go(Film *f) {
    if (InterlockedDecrement(&f->refs)) return;
    CloseHandle(f->changed);
    free(f->picture);
    free(f->url);
    free(f);
}

static bool is_gone(Film *f) {
    AcquireSRWLockShared(&f->lock);
    bool gone = f->gone;
    ReleaseSRWLockShared(&f->lock);
    return gone;
}

// Hands a picture of it to the window. The film owns it from here on.
static void give(Film *f, uint8_t *picture) {
    AcquireSRWLockExclusive(&f->lock);
    uint8_t *old = f->picture;
    f->picture = picture;
    bool tell = !f->fresh && !f->gone;
    f->fresh = true;
    HWND window = f->window;
    ReleaseSRWLockExclusive(&f->lock);
    free(old);
    if (tell) PostMessageW(window, WM_APP, 0, 0);
}

// --- Its files

// The body of what is at `url`, up to MOST bytes, or NULL. To free.
static uint8_t *fetch(Film *f, const wchar_t *url, size_t *len) {
    wchar_t host[128], path[512];
    URL_COMPONENTS parts = { .dwStructSize = sizeof parts, .lpszHostName = host, .dwHostNameLength = 128, .lpszUrlPath = path, .dwUrlPathLength = 512 };
    DWORD status = 0, size = sizeof status, secure = WINHTTP_FLAG_SECURE;
    uint8_t *body = NULL;
    if (!WinHttpCrackUrl(url, 0, 0, &parts)) return NULL;
    HINTERNET net = WinHttpOpen(L"Bloodcast", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0), to = net ? WinHttpConnect(net, host, INTERNET_DEFAULT_HTTPS_PORT, 0) : NULL;
    HINTERNET ask = to ? WinHttpOpenRequest(to, L"GET", path, NULL, NULL, WINHTTP_DEFAULT_ACCEPT_TYPES, secure) : NULL;
    bool ok = ask && WinHttpSendRequest(ask, NULL, 0, NULL, 0, 0, 0) && WinHttpReceiveResponse(ask, NULL)
        && WinHttpQueryHeaders(ask, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &size, NULL) && status == 200 && (body = malloc(MOST));
    *len = 0;
    for (DWORD got = 1; ok && got; *len += got) ok = WinHttpReadData(ask, body + *len, (DWORD)(MOST - *len), &got) && *len + got < MOST && !is_gone(f);
    if (ask) WinHttpCloseHandle(ask);
    if (to) WinHttpCloseHandle(to);
    if (net) WinHttpCloseHandle(net);
    if (!ok) free(body), body = NULL;
    return body;
}

// Where its file of `type` is, from the last time or from GitHub. It begins with `start`, `skip` bytes in. Each release has a
// folder of its own there. NULL without an answer.
static wchar_t *file_of(Film *f, const wchar_t *type, const char *start, size_t skip) {
    char name[88], release[88];
    wchar_t *base = NULL, *path = calloc(1024, sizeof *path), from[400], fresh[1060];
    if (!path || !bc_film_name(f->url, name, release) || FAILED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &base))) return CoTaskMemFree(base), free(path), NULL;
    int at = swprintf(path, 1000, L"%ls\\Bloodcast\\news\\%hs", base, release);
    CoTaskMemFree(base);
    if (at < 0) return free(path), NULL;
    SHCreateDirectoryExW(NULL, path, NULL);
    swprintf(path + at, 1000 - (size_t)at, L"\\%hs.%ls", name, type);
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return path;
    size_t len = 0;
    swprintf(from, 400, L"%.*hs%ls", (int)strlen(f->url) - 3, f->url, type);
    uint8_t *body = fetch(f, from, &len);
    bool kept = body && len > skip + strlen(start) && !memcmp(body + skip, start, strlen(start));
    // Another Bloodcast may be at it too.
    swprintf(fresh, 1060, L"%ls.%lu-%lu", path, GetCurrentProcessId(), GetCurrentThreadId());
    if (kept) {
        DWORD wrote = 0;
        HANDLE file = CreateFileW(fresh, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        kept = file != INVALID_HANDLE_VALUE && WriteFile(file, body, (DWORD)len, &wrote, NULL) && wrote == len;
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        if (!kept || !MoveFileExW(fresh, path, MOVEFILE_REPLACE_EXISTING)) DeleteFileW(fresh), kept = false;
    }
    free(body);
    if (!kept) free(path), path = NULL;
    return path;
}

static bool show_still(Film *f) {
    wchar_t *path = file_of(f, L"jpg", "\xFF\xD8\xFF", 0);
    IWICImagingFactory *wic = NULL;
    IWICBitmapDecoder *in = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICBitmapScaler *sized = NULL;
    IWICBitmapSource *out = NULL;
    const UINT row = (UINT)f->px_w * 4, all = row * (UINT)f->px_h;
    uint8_t *picture = path ? malloc(all) : NULL;
    bool ok = picture && SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&wic))
        && SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(wic, path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &in)) && SUCCEEDED(IWICBitmapDecoder_GetFrame(in, 0, &frame))
        && SUCCEEDED(IWICImagingFactory_CreateBitmapScaler(wic, &sized)) && SUCCEEDED(IWICBitmapScaler_Initialize(sized, (IWICBitmapSource *)frame, (UINT)f->px_w, (UINT)f->px_h, WICBitmapInterpolationModeFant))
        && SUCCEEDED(WICConvertBitmapSource(&GUID_WICPixelFormat32bppPBGRA, (IWICBitmapSource *)sized, &out)) && SUCCEEDED(IWICBitmapSource_CopyPixels(out, NULL, row, all, picture));
    DROP(out); DROP(sized); DROP(frame); DROP(in); DROP(wic);
    // One that cannot be read is fetched anew.
    if (path && !ok) DeleteFileW(path);
    free(path);
    if (ok) give(f, picture);
    else free(picture);
    return ok;
}

// --- What plays it

static struct {
    typeof(&MFStartup) start;
    typeof(&MFCreateAttributes) attributes;
    typeof(&MFCreateMediaType) type;
    typeof(&MFCreateSourceReaderFromURL) reader;
} mf;

static BOOL CALLBACK find_mf(INIT_ONCE *once, void *unused, void **out) {
    HMODULE plat = LoadLibraryExW(L"mfplat.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32), read = LoadLibraryExW(L"mfreadwrite.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (plat && read) {
        mf.start = (typeof(mf.start))(void *)GetProcAddress(plat, "MFStartup");
        mf.attributes = (typeof(mf.attributes))(void *)GetProcAddress(plat, "MFCreateAttributes");
        mf.type = (typeof(mf.type))(void *)GetProcAddress(plat, "MFCreateMediaType");
        mf.reader = (typeof(mf.reader))(void *)GetProcAddress(read, "MFCreateSourceReaderFromURL");
    }
    if (!mf.start || !mf.attributes || !mf.type || !mf.reader || FAILED(mf.start(MF_VERSION, MFSTARTUP_LITE))) InterlockedExchange(&never, 1);
    (void)once, (void)unused, (void)out;
    return TRUE;
}

enum { PICTURES = (int)MF_SOURCE_READER_FIRST_VIDEO_STREAM, EVERYTHING = (int)MF_SOURCE_READER_ALL_STREAMS };

// Its pictures come as large as they are shown.
static IMFSourceReader *open_film(Film *f, const wchar_t *path) {
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    InitOnceExecuteOnce(&once, find_mf, NULL, NULL);
    if (never) return NULL;
    IMFAttributes *how = NULL;
    IMFMediaType *as = NULL;
    IMFSourceReader *in = NULL;
    bool ok = SUCCEEDED(mf.attributes(&how, 1)) && SUCCEEDED(IMFAttributes_SetUINT32(how, &MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE)) && SUCCEEDED(mf.reader(path, how, &in))
        && SUCCEEDED(IMFSourceReader_SetStreamSelection(in, (DWORD)EVERYTHING, FALSE)) && SUCCEEDED(IMFSourceReader_SetStreamSelection(in, (DWORD)PICTURES, TRUE)) && SUCCEEDED(mf.type(&as))
        && SUCCEEDED(IMFMediaType_SetGUID(as, &MF_MT_MAJOR_TYPE, &MFMediaType_Video)) && SUCCEEDED(IMFMediaType_SetGUID(as, &MF_MT_SUBTYPE, &MFVideoFormat_RGB32))
        && SUCCEEDED(IMFMediaType_SetUINT64(as, &MF_MT_FRAME_SIZE, (UINT64)f->px_w << 32 | (UINT32)f->px_h)) && SUCCEEDED(IMFMediaType_SetUINT64(as, &MF_MT_PIXEL_ASPECT_RATIO, (UINT64)1 << 32 | 1))
        && SUCCEEDED(IMFSourceReader_SetCurrentMediaType(in, (DWORD)PICTURES, NULL, as));
    DROP(as); DROP(how);
    if (!ok) DROP(in);
    return in;
}

static uint8_t *pixels_of(const Film *f, IMFSample *sample) {
    const size_t row = (size_t)f->px_w * 4, all = row * (size_t)f->px_h;
    IMFMediaBuffer *buffer = NULL;
    IMF2DBuffer *flat = NULL;
    BYTE *from = NULL;
    LONG step = (LONG)row;
    DWORD len = 0;
    uint8_t *picture = malloc(all);
    bool ok = picture && SUCCEEDED(IMFSample_ConvertToContiguousBuffer(sample, &buffer)), is_flat = ok && SUCCEEDED(IMFMediaBuffer_QueryInterface(buffer, &IID_IMF2DBuffer, (void **)&flat));
    if (is_flat) ok = SUCCEEDED(IMF2DBuffer_Lock2D(flat, &from, &step));
    else ok = ok && SUCCEEDED(IMFMediaBuffer_Lock(buffer, &from, NULL, &len)) && len >= all;
    for (int y = 0; ok && y < f->px_h; y++) memcpy(picture + (size_t)y * row, from + (ptrdiff_t)y * step, row);
    // The fourth byte of each has no meaning there.
    for (size_t i = 3; ok && i < all; i += 4) picture[i] = 255;
    if (is_flat && from) IMF2DBuffer_Unlock2D(flat);
    else if (from) IMFMediaBuffer_Unlock(buffer);
    DROP(flat); DROP(buffer);
    if (!ok) free(picture), picture = NULL;
    return picture;
}

static LONGLONG now_100ns(void) {
    LARGE_INTEGER now, second;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&second);
    return (LONGLONG)((double)now.QuadPart / (double)second.QuadPart * 1e7);
}

static bool goes_on(Film *f, bool *gone) {
    AcquireSRWLockShared(&f->lock);
    bool goes = f->goes && !f->gone;
    *gone = f->gone;
    ReleaseSRWLockShared(&f->lock);
    return goes;
}

// Plays it again and again, until it is gone. Returns false when it can't.
static bool play(Film *f, IMFSourceReader *in) {
    LONGLONG began = 0, seen = 0;
    bool any = false, gone = false;
    for (;;) {
        if (!goes_on(f, &gone)) {
            if (gone) return true;
            const LONGLONG from = now_100ns();
            WaitForSingleObject(f->changed, INFINITE);
            if (began) began += now_100ns() - from;
            continue;
        }
        DWORD flags = 0;
        LONGLONG when = 0;
        IMFSample *sample = NULL;
        if (FAILED(IMFSourceReader_ReadSample(in, (DWORD)PICTURES, 0, NULL, &flags, &when, &sample)) || flags & MF_SOURCE_READERF_ERROR) { DROP(sample); return false; }
        if (sample) {
            LONGLONG lasts = 0;
            if (!began) began = now_100ns() - when;
            IMFSample_GetSampleDuration(sample, &lasts);
            seen = when + (lasts > 0 ? lasts : 166667);
            LONGLONG early = began + when - now_100ns();
            uint8_t *picture = early > -500000 ? pixels_of(f, sample) : NULL;
            while ((early = began + when - now_100ns()) > 10000 && WaitForSingleObject(f->changed, (DWORD)(early / 10000)) == WAIT_OBJECT_0 && goes_on(f, &gone)) {}
            if (picture) give(f, picture), any = true;
            DROP(sample);
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            PROPVARIANT start = { .vt = VT_I8 };
            if (!any || FAILED(IMFSourceReader_SetCurrentPosition(in, &GUID_NULL, &start))) return false;
            began += seen;
            // Long away, as after sleep, it goes on from now.
            if (began < now_100ns() - 10000000) began = 0;
        }
    }
}

static DWORD WINAPI beside(void *data) {
    Film *f = data;
    const bool com = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    SetThreadExecutionState(ES_CONTINUOUS);
    bool posed = false;
    ULONGLONG pose_at = 0, film_at = 0;
    while (!is_gone(f)) {
        const ULONGLONG now = GetTickCount64();
        if (!posed && now >= pose_at) {
            posed = show_still(f);
            pose_at = GetTickCount64() + AGAIN;
            continue;
        }
        AcquireSRWLockShared(&f->lock);
        const bool wanted = f->wanted && !never;
        ReleaseSRWLockShared(&f->lock);
        // One that comes next is fetched before it does.
        if (wanted && now >= film_at) {
            wchar_t *path = file_of(f, L"mp4", "ftyp", 4);
            IMFSourceReader *in = path ? open_film(f, path) : NULL;
            if (path && (!in || !play(f, in)) && !is_gone(f)) InterlockedExchange(&never, 1);
            DROP(in);
            free(path);
            film_at = GetTickCount64() + AGAIN;
            // Its button comes back, as a click is what is left.
            if (never) PostMessageW(f->window, WM_APP, 0, 0);
            continue;
        }
        ULONGLONG next = posed ? 0 : pose_at;
        if (wanted && (!next || film_at < next)) next = film_at;
        WaitForSingleObject(f->changed, next ? (DWORD)(next > now ? next - now : 1) : INFINITE);
    }
    if (com) CoUninitialize();
    let_go(f);
    return 0;
}

// --- On the screen

static float clamped(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

// How much of what lies `y` points down is not faded, as the words around it are.
static float unfaded(float y, float high) {
    const PaletteFade *f = &bc_palette_fade;
    if (y < f->head) return 0;
    float a = f->top > 0 ? (y - f->head) / f->top : 1, b = f->whole > f->gone ? (high - y - f->gone) / (f->whole - f->gone) : 1;
    a = clamped(a < b ? a : b);
    return a * a * (3 - 2 * a);
}

// How much of a pixel the button's sign covers: a triangle, which looks right a little right of the middle.
static float in_sign(float x, float y, float scale) { return clamped(fminf(x + 6, (11 - x) * 0.488f - fabsf(y) * 0.873f) * scale + 0.5f); }

static void paint(Film *f) {
    RECT of;
    HWND palette = bc_palette();
    AcquireSRWLockExclusive(&f->lock);
    f->fresh = false;
    ReleaseSRWLockExclusive(&f->lock);
    if (!f->laid || !palette || !GetWindowRect(palette, &of)) return;
    const float scale = bc_scale_of(palette), high = (float)(of.bottom - of.top) / scale;
    const int w = f->px_w, h = f->px_h;
    HDC dc = CreateCompatibleDC(NULL);
    BITMAPINFO info = { .bmiHeader = { .biSize = sizeof info.bmiHeader, .biWidth = w, .biHeight = -h, .biPlanes = 1, .biBitCount = 32 } };
    uint8_t *out = NULL;
    HBITMAP on = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&out, NULL, 0);
    if (!on) { DeleteDC(dc); return; }
    AcquireSRWLockShared(&f->lock);
    const bool still = !f->wanted || never;
    const float bend = BEND * scale;
    for (int y = 0; y < h; y++) {
        const float row = f->shown * unfaded(f->y + ((float)y + 0.5f) / scale, high);
        uint8_t *to = out + (size_t)y * (size_t)w * 4;
        const uint8_t *from = f->picture ? f->picture + (size_t)y * (size_t)w * 4 : NULL;
        if (!(row > 0)) { memset(to, 0, (size_t)w * 4); continue; }
        for (int x = 0; x < w; x++, to += 4) {
            // What stands there until the picture comes.
            float c[4] = { 0.07f, 0.07f, 0.07f, 0.14f }, a = row;
            if (from) for (int k = 0; k < 4; k++) c[k] = (float)from[x * 4 + k] / 255;
            const float dx = bend - fminf((float)x + 0.5f, (float)(w - x) - 0.5f), dy = bend - fminf((float)y + 0.5f, (float)(h - y) - 0.5f);
            if (dx > 0 && dy > 0) a *= clamped(bend - sqrtf(dx * dx + dy * dy) + 0.5f);
            if (still) {
                const float bx = (float)x + 0.5f - (float)w / 2, by = (float)y + 0.5f - (float)h / 2, away = PLAY / 2 * scale - sqrtf(bx * bx + by * by);
                if (away > -1) {
                    const float dark = 0.55f * clamped(away + 0.5f), sign = in_sign(bx / scale, by / scale, scale);
                    for (int k = 0; k < 4; k++) c[k] = (c[k] * (1 - dark) + (k == 3 ? dark : 0)) * (1 - sign) + sign;
                }
            }
            for (int k = 0; k < 4; k++) to[k] = (uint8_t)lroundf(c[k] * a * 255);
        }
    }
    ReleaseSRWLockShared(&f->lock);
    HGDIOBJ was = SelectObject(dc, on);
    // On whole pixels, so that it is as sharp as it was made.
    POINT at = { of.left + (LONG)lroundf(f->x * scale), of.top + (LONG)lroundf(f->y * scale) }, start = {};
    SIZE size = { w, h };
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(f->window, NULL, &at, &size, dc, &start, 0, &blend, ULW_ALPHA);
    SelectObject(dc, was);
    DeleteObject(on);
    DeleteDC(dc);
    if (f->seen && IsWindowVisible(palette)) ShowWindow(f->window, SW_SHOWNOACTIVATE);
    else ShowWindow(f->window, SW_HIDE);
}

static LRESULT CALLBACK screen(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    Film *f = msg == WM_APP ? (Film *)GetWindowLongPtrW(window, GWLP_USERDATA) : NULL;
    if (f) return paint(f), 0;
    return DefWindowProcW(window, msg, wp, lp);
}

static Film *begin(const char *url, int px_w, int px_h, bool wanted) {
    const WNDCLASSEXW kind = { .cbSize = sizeof kind, .lpfnWndProc = screen, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"BloodcastFilm" };
    RegisterClassExW(&kind);
    Film *f = calloc(1, sizeof *f);
    if (!f) return NULL;
    *f = (Film){ .url = _strdup(url), .px_w = px_w, .px_h = px_h, .wanted = wanted, .refs = 2, .changed = CreateEventW(NULL, FALSE, FALSE, NULL) };
    f->window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, kind.lpszClassName, L"", WS_POPUP, 0, 0, px_w, px_h, bc_palette(), NULL, kind.hInstance, NULL);
    HANDLE thread = NULL;
    if (f->url && f->changed && f->window) {
        SetWindowLongPtrW(f->window, GWLP_USERDATA, (LONG_PTR)f);
        thread = CreateThread(NULL, 0, beside, f, 0, NULL);
    }
    if (!thread) {
        if (f->window) DestroyWindow(f->window);
        f->refs = 1;
        return let_go(f), NULL;
    }
    CloseHandle(thread);
    return f;
}

static void end(Film *f) {
    AcquireSRWLockExclusive(&f->lock);
    f->gone = true;
    ReleaseSRWLockExclusive(&f->lock);
    SetEvent(f->changed);
    SetWindowLongPtrW(f->window, GWLP_USERDATA, 0);
    DestroyWindow(f->window);
    let_go(f);
}

static void set_going(Film *f) {
    AcquireSRWLockExclusive(&f->lock);
    f->goes = f->seen && f->wanted;
    ReleaseSRWLockExclusive(&f->lock);
    SetEvent(f->changed);
}

static Film **film_at(const char *url) {
    for (int i = 0; i < FILMS; i++) if (url ? films[i] && !strcmp(films[i]->url, url) : !films[i]) return &films[i];
    return NULL;
}

// Lays the films over the notes. `urls` has one in each line, and `rects` x, y, width, height and opacity of each, in points from
// the palette's top left. Those that are not named any more go. Returns 1 when one of them moved. That is not shown before
// `bloodcast_films_go`.
uint64_t bloodcast_films(const uint8_t *urls, size_t len, const float *rects, size_t count) {
    static bool any;
    static PaletteFade faded;
    HWND palette = bc_palette();
    RECT of;
    if (!palette || !IsWindowVisible(palette) || !GetWindowRect(palette, &of)) count = 0;
    if (!count && !any) return 0;
    const float scale = bc_scale_of(palette), wide = (float)(of.right - of.left) / scale, high = (float)(of.bottom - of.top) / scale;
    bool named[FILMS] = {}, moved = memcmp(&faded, &bc_palette_fade, sizeof faded) != 0;
    faded = bc_palette_fade;
    char *all = text_of(urls, len), *url = all;
    for (size_t i = 0; url && i + 4 < count; i += 5) {
        char *next = strchr(url, '\n'), name[88], release[88];
        if (next) *next++ = 0;
        const float *r = rects + i;
        const int px_w = (int)lroundf(r[2] * scale), px_h = (int)lroundf(r[3] * scale);
        Film **place = film_at(url);
        bool wanted = !never && !bloodcast_less_motion();
        if (place && ((*place)->px_w != px_w || (*place)->px_h != px_h)) {
            wanted = (*place)->wanted;
            end(*place), *place = NULL;
        }
        if (!place && bc_film_name(url, name, release)) place = film_at(NULL);
        if (place && !*place && px_w > 0 && px_h > 0 && px_w <= 8192 && px_h <= 8192) *place = begin(url, px_w, px_h, wanted);
        url = next;
        if (!place || !*place) continue;
        Film *f = *place;
        named[place - films] = true;
        const float x = bc_palette_turned() ? wide - r[0] - r[2] : r[0];
        if (!f->laid || x != f->x || r[1] != f->y || r[4] != f->shown) moved = true;
        f->x = x, f->y = r[1], f->w = r[2], f->h = r[3], f->shown = r[4], f->laid = true;
        const bool seen = f->shown > 0 && f->y < high && f->y + f->h > bc_palette_fade.head;
        if (seen != f->seen) f->seen = seen, set_going(f);
    }
    free(all);
    any = false;
    for (int i = 0; i < FILMS; i++) if (films[i]) {
        if (named[i]) any = true;
        else end(films[i]), films[i] = NULL;
    }
    return any && moved;
}

static void paint_all(void) { for (int i = 0; i < FILMS; i++) if (films[i]) paint(films[i]); }

// Shows what `bloodcast_films` moved, with the words that were drawn since.
void bloodcast_films_go(uint64_t window) { (void)window; paint_all(); }

// Plays the film, or stops it.
void bloodcast_film_press(const uint8_t *url, size_t len) {
    char *text = text_of(url, len);
    Film **f = text ? film_at(text) : NULL;
    if (never) bloodcast_open(0, url, len);
    else if (f) {
        AcquireSRWLockExclusive(&(*f)->lock);
        (*f)->wanted = !(*f)->wanted;
        ReleaseSRWLockExclusive(&(*f)->lock);
        set_going(*f);
        paint(*f);
    }
    free(text);
}

void bc_films_follow(void) {
    RECT of;
    HWND palette = bc_palette();
    if (!palette || !GetWindowRect(palette, &of)) return;
    const float scale = bc_scale_of(palette);
    for (int i = 0; i < FILMS; i++) if (films[i] && films[i]->laid)
        SetWindowPos(films[i]->window, NULL, of.left + (int)lroundf(films[i]->x * scale), of.top + (int)lroundf(films[i]->y * scale), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// The palette is gone for now. What Blood says next comes only when it is back.
void bc_films_hide(void) {
    for (int i = 0; i < FILMS; i++) if (films[i]) {
        ShowWindow(films[i]->window, SW_HIDE);
        films[i]->seen = films[i]->laid = false;
        set_going(films[i]);
    }
}
