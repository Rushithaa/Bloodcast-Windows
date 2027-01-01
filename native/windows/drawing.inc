// What turns files, drawings and emoji into straight RGBA, with WIC, Direct2D and DirectWrite. Part of icons.c.
#include <d2d1.h>
#include <dwmapi.h>
#include <math.h>
#include <process.h>
#include <roapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <stdio.h>
#include <wincodec.h>
#include <winhttp.h>
#include <winstring.h>

#define strncasecmp _strnicmp
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifndef M_PI_2
#define M_PI_2 (M_PI / 2)
#endif
static const char *strchrnul(const char *s, int c) { while (*s && *s != (char)c) s++; return s; }
static void *memmem(const void *in, size_t len, const void *what, size_t n) {
    const char *at = in, *end = at + len;
    for (; n && (size_t)(end - at) >= n && (at = memchr(at, *(const char *)what, (size_t)(end - at) - n + 1)); at++) if (!memcmp(at, what, n)) return (void *)at;
    return NULL;
}

#undef near
#undef far
#include "../drawn_picture.inc"
#include "../glyph.inc"
#include "../dots.h"

#define DROP(p) ((p) ? (void)(IUnknown_Release((IUnknown *)(p)), (p) = NULL) : (void)0)

// A box for a picture, in pixels. `grow` is how many of its pixels one dot of the picture may take at most.
typedef struct { uint32_t w, h; float grow, scale, radius; } Box;

static size_t room_of(const Box *b) { return (size_t)b->w * b->h * 4; }

static void fit(const Box *b, double w, double h, uint32_t *out_w, uint32_t *out_h) {
    double by = fmin(fmin(b->w / w, b->h / h), b->grow);
    *out_w = (uint32_t)fmax(1, round(w * by)), *out_h = (uint32_t)fmax(1, round(h * by));
}

static uint8_t *place(const Box *b, uint32_t w, uint32_t h, uint8_t *out) { return out + ((size_t)((b->h - h) / 2) * b->w + (b->w - w) / 2) * 4; }

// Premultiplied BGRA as straight RGBA.
static void straight(const uint8_t *from, size_t row, uint32_t w, uint32_t h, uint8_t *to, size_t to_row) {
    for (uint32_t y = 0; y < h; y++) for (uint32_t x = 0; x < w; x++) {
        const uint8_t *p = from + y * row + x * 4;
        uint8_t *q = to + y * to_row + x * 4;
        const uint32_t a = p[3];
        for (int k = 0; k < 3; k++) q[k] = (uint8_t)(a ? min(255u, (p[2 - k] * 255u + a / 2) / a) : 0);
        q[3] = (uint8_t)a;
    }
}

static void round_corners(const Box *b, uint32_t w, uint32_t h, uint8_t *out) {
    const float r = fminf((float)(corner_of(b->radius / b->scale, w / b->scale, h / b->scale) * b->scale), (float)min(w, h) / 2);
    uint8_t *at = place(b, w, h, out);
    for (uint32_t y = 0; r > 0 && y < h; y++) for (uint32_t x = 0; x < w; x++) {
        const float px = (float)x + 0.5f, py = (float)y + 0.5f;
        const float dx = fmaxf(0, fmaxf(r - px, px - ((float)w - r))), dy = fmaxf(0, fmaxf(r - py, py - ((float)h - r)));
        if (dx == 0 || dy == 0) continue;
        uint8_t *a = &at[((size_t)y * b->w + x) * 4 + 3];
        *a = (uint8_t)lroundf((float)*a * fminf(1, fmaxf(0, r + 0.5f - sqrtf(dx * dx + dy * dy))));
    }
}

// COM for this thread, for as long as it lives.
static void begin_com(void) {
    static _Thread_local bool begun;
    if (!begun) begun = true, (void)CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
}

static IWICImagingFactory *wic(void) {
    IWICImagingFactory *f = NULL;
    begin_com();
    return SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f)) ? f : NULL;
}

// --- Pictures of points

// Draws `source`, premultiplied BGRA, into the middle of the box.
static bool draw_source(IWICImagingFactory *f, IWICBitmapSource *source, const Box *b, uint8_t *out, uint32_t *w, uint32_t *h) {
    IWICBitmapScaler *less = NULL;
    UINT own_w = 0, own_h = 0;
    uint8_t *px = NULL;
    bool ok = SUCCEEDED(IWICBitmapSource_GetSize(source, &own_w, &own_h)) && own_w && own_h;
    if (ok) {
        fit(b, own_w, own_h, w, h);
        if (*w != own_w || *h != own_h) {
            ok = SUCCEEDED(IWICImagingFactory_CreateBitmapScaler(f, &less)) && SUCCEEDED(IWICBitmapScaler_Initialize(less, source, *w, *h, WICBitmapInterpolationModeFant));
            source = (IWICBitmapSource *)less;
        }
        ok = ok && (px = malloc((size_t)*w * *h * 4)) && SUCCEEDED(IWICBitmapSource_CopyPixels(source, NULL, *w * 4, *w * *h * 4, px));
    }
    if (ok) straight(px, (size_t)*w * 4, *w, *h, place(b, *w, *h, out), (size_t)b->w * 4);
    free(px);
    DROP(less);
    return ok;
}

static WICBitmapTransformOptions turn_of(IWICBitmapFrameDecode *frame) {
    static const WICBitmapTransformOptions turns[] = { 0, 0, WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate180, WICBitmapTransformFlipVertical,
        WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate90, WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate270 };
    IWICMetadataQueryReader *about = NULL;
    PROPVARIANT v;
    PropVariantInit(&v);
    unsigned is = 1;
    if (SUCCEEDED(IWICBitmapFrameDecode_GetMetadataQueryReader(frame, &about)) && SUCCEEDED(IWICMetadataQueryReader_GetMetadataByName(about, L"System.Photo.Orientation", &v)) && v.vt == VT_UI2) is = v.uiVal;
    PropVariantClear(&v);
    DROP(about);
    return is < sizeof turns / sizeof *turns ? turns[is] : 0;
}

// The first picture of a file, or the largest one of an icon.
static IWICBitmapFrameDecode *frame_of(IWICBitmapDecoder *d) {
    IWICBitmapFrameDecode *best = NULL;
    UINT count = 0, widest = 0;
    GUID kind = {};
    IWICBitmapDecoder_GetContainerFormat(d, &kind);
    if (FAILED(IWICBitmapDecoder_GetFrameCount(d, &count))) return NULL;
    if (!IsEqualGUID(&kind, &GUID_ContainerFormatIco)) count = min(count, 1);
    for (UINT i = 0; i < count; i++) {
        IWICBitmapFrameDecode *one = NULL;
        UINT w = 0, h = 0;
        if (FAILED(IWICBitmapDecoder_GetFrame(d, i, &one))) continue;
        IWICBitmapFrameDecode_GetSize(one, &w, &h);
        if (w <= widest) { DROP(one); continue; }
        DROP(best);
        best = one, widest = w;
    }
    return best;
}

typedef enum { PICTURE_NONE, PICTURE_THERE, PICTURE_TOO_LARGE } Opened;

static IWICBitmapDecoder *decoder_of(IWICImagingFactory *f, const wchar_t *path, const uint8_t *bytes, size_t len, IWICStream **stream) {
    IWICBitmapDecoder *d = NULL;
    if (path) { IWICImagingFactory_CreateDecoderFromFilename(f, path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d); return d; }
    if (len > UINT32_MAX || FAILED(IWICImagingFactory_CreateStream(f, stream)) || FAILED(IWICStream_InitializeFromMemory(*stream, (BYTE *)bytes, (DWORD)len))) return NULL;
    IWICImagingFactory_CreateDecoderFromStream(f, (IStream *)*stream, NULL, WICDecodeMetadataCacheOnDemand, &d);
    return d;
}

// Decodes a file, or `bytes` when `path` is NULL. A picture of more than `most` dots is left alone.
static bool draw_picture(const wchar_t *path, const uint8_t *bytes, size_t len, double most, const Box *b, uint8_t *out, uint32_t *w, uint32_t *h) {
    IWICImagingFactory *f = wic();
    IWICStream *stream = NULL;
    IWICBitmapDecoder *d = f ? decoder_of(f, path, bytes, len, &stream) : NULL;
    IWICBitmapFrameDecode *frame = d ? frame_of(d) : NULL;
    IWICBitmapSource *plain = NULL;
    IWICBitmapScaler *less = NULL;
    IWICBitmap *held = NULL;
    IWICBitmapFlipRotator *turned = NULL;
    UINT own_w = 0, own_h = 0;
    bool ok = frame && SUCCEEDED(IWICBitmapFrameDecode_GetSize(frame, &own_w, &own_h)) && own_w && own_h && (double)own_w * own_h <= most
        && SUCCEEDED(WICConvertBitmapSource(&GUID_WICPixelFormat32bppPBGRA, (IWICBitmapSource *)frame, &plain));
    if (ok) {
        const WICBitmapTransformOptions turn = turn_of(frame);
        IWICBitmapSource *is = plain;
        if (turn) {
            // A picture is read in lines, so one that lies on its side is made small before it is turned.
            const bool side = turn & (WICBitmapTransformRotate90 & WICBitmapTransformRotate270);
            const Box lying = { side ? b->h : b->w, side ? b->w : b->h, b->grow, b->scale, 0 };
            uint32_t sw, sh;
            fit(&lying, own_w, own_h, &sw, &sh);
            ok = SUCCEEDED(IWICImagingFactory_CreateBitmapScaler(f, &less)) && SUCCEEDED(IWICBitmapScaler_Initialize(less, plain, sw, sh, WICBitmapInterpolationModeFant))
                && SUCCEEDED(IWICImagingFactory_CreateBitmapFromSource(f, (IWICBitmapSource *)less, WICBitmapCacheOnLoad, &held))
                && SUCCEEDED(IWICImagingFactory_CreateBitmapFlipRotator(f, &turned)) && SUCCEEDED(IWICBitmapFlipRotator_Initialize(turned, (IWICBitmapSource *)held, turn));
            is = (IWICBitmapSource *)turned;
        }
        // It is as large as it may be already.
        Box as_is = *b;
        if (turn) as_is.grow = 1;
        ok = ok && draw_source(f, is, &as_is, out, w, h);
    }
    DROP(turned), DROP(held), DROP(less), DROP(plain), DROP(frame), DROP(d), DROP(stream), DROP(f);
    return ok;
}

// Writes premultiplied BGRA as a PNG, or opaque with `solid`.
static bool write_png(const wchar_t *path, const uint8_t *bgra, UINT w, UINT h, bool solid) {
    IWICImagingFactory *f = wic();
    IWICBitmap *bitmap = NULL;
    IWICStream *stream = NULL;
    IWICBitmapEncoder *e = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    IWICBitmapSource *as = NULL;
    WICPixelFormatGUID format = solid ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA;
    bool ok = f && SUCCEEDED(IWICImagingFactory_CreateBitmapFromMemory(f, w, h, solid ? &GUID_WICPixelFormat32bppBGR : &GUID_WICPixelFormat32bppPBGRA, w * 4, w * h * 4, (BYTE *)bgra, &bitmap))
        && SUCCEEDED(WICConvertBitmapSource(&format, (IWICBitmapSource *)bitmap, &as))
        && SUCCEEDED(IWICImagingFactory_CreateStream(f, &stream)) && SUCCEEDED(IWICStream_InitializeFromFilename(stream, path, GENERIC_WRITE))
        && SUCCEEDED(IWICImagingFactory_CreateEncoder(f, &GUID_ContainerFormatPng, NULL, &e)) && SUCCEEDED(IWICBitmapEncoder_Initialize(e, (IStream *)stream, WICBitmapEncoderNoCache))
        && SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(e, &frame, NULL)) && SUCCEEDED(IWICBitmapFrameEncode_Initialize(frame, NULL)) && SUCCEEDED(IWICBitmapFrameEncode_SetSize(frame, w, h))
        && SUCCEEDED(IWICBitmapFrameEncode_SetPixelFormat(frame, &format)) && SUCCEEDED(IWICBitmapFrameEncode_WriteSource(frame, as, NULL))
        && SUCCEEDED(IWICBitmapFrameEncode_Commit(frame)) && SUCCEEDED(IWICBitmapEncoder_Commit(e));
    DROP(frame), DROP(e), DROP(stream), DROP(as), DROP(bitmap), DROP(f);
    return ok;
}

// The pixels of a bitmap as the system has them, `w` x `h`, from the top.
static uint8_t *bitmap_pixels(HBITMAP bitmap, UINT *w, UINT *h) {
    BITMAP is = {};
    if (!bitmap || !GetObjectW(bitmap, sizeof is, &is) || is.bmWidth <= 0 || is.bmHeight == 0) return NULL;
    *w = (UINT)is.bmWidth, *h = (UINT)abs(is.bmHeight);
    uint8_t *px = calloc((size_t)*w * *h, 4);
    BITMAPINFO how = { .bmiHeader = { .biSize = sizeof how.bmiHeader, .biWidth = (LONG)*w, .biHeight = -(LONG)*h, .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB } };
    HDC dc = GetDC(NULL);
    const bool ok = px && GetDIBits(dc, bitmap, 0, *h, px, &how, DIB_RGB_COLORS) == (int)*h;
    ReleaseDC(NULL, dc);
    if (ok) return px;
    free(px);
    return NULL;
}

// A bitmap of the shell is premultiplied. Some have no alpha at all, and some are straight.
static bool draw_bitmap(HBITMAP bitmap, const Box *b, uint8_t *out, uint32_t *w, uint32_t *h) {
    UINT bw = 0, bh = 0;
    uint8_t *px = bitmap_pixels(bitmap, &bw, &bh);
    const size_t count = (size_t)bw * bh;
    bool clear = true, multiplied = true;
    for (size_t i = 0; px && i < count; i++) {
        const uint8_t *p = px + i * 4;
        if (p[3]) clear = false;
        if (max(p[0], max(p[1], p[2])) > p[3]) multiplied = false;
    }
    for (size_t i = 0; px && (clear || !multiplied) && i < count; i++) {
        uint8_t *p = px + i * 4;
        if (clear) p[3] = 255; else for (int k = 0; k < 3; k++) p[k] = (uint8_t)((p[k] * p[3] + 127) / 255);
    }
    IWICImagingFactory *f = px ? wic() : NULL;
    IWICBitmap *source = NULL;
    const bool ok = f && SUCCEEDED(IWICImagingFactory_CreateBitmapFromMemory(f, bw, bh, &GUID_WICPixelFormat32bppPBGRA, bw * 4, bw * bh * 4, px, &source)) && draw_source(f, (IWICBitmapSource *)source, b, out, w, h);
    DROP(source), DROP(f);
    free(px);
    return ok;
}

// What the shell shows for a file or an app: its picture, or its icon.
static bool draw_shell(const wchar_t *path, bool icon, const Box *b, uint8_t *out, uint32_t *w, uint32_t *h) {
    IShellItemImageFactory *item = NULL;
    HBITMAP bitmap = NULL;
    begin_com();
    if (FAILED(SHCreateItemFromParsingName(path, NULL, &IID_IShellItemImageFactory, (void **)&item))) return false;
    const HRESULT got = IShellItemImageFactory_GetImage(item, ((SIZE){ (LONG)b->w, (LONG)b->h }), icon ? SIIGBF_ICONONLY | SIIGBF_SCALEUP : SIIGBF_THUMBNAILONLY, &bitmap);
    DROP(item);
    const bool ok = SUCCEEDED(got) && draw_bitmap(bitmap, b, out, w, h);
    if (bitmap) DeleteObject(bitmap);
    return ok;
}

// --- Direct2D. Its headers and dwrite.h have their interfaces for C++ only, so what is used of them is called by its place in the tables.

typedef struct { void **does; } Com;
#define CALL(o, at, kinds, ...) ((HRESULT(STDMETHODCALLTYPE *) kinds)((Com *)(o))->does[at])(o, __VA_ARGS__)
#define TELL(o, at, kinds, ...) ((void(STDMETHODCALLTYPE *) kinds)((Com *)(o))->does[at])(o, __VA_ARGS__)
enum { FACTORY_ON_BITMAP = 13 };
enum { ON_BRUSH = 8, ON_LAYOUT = 28, ON_TRANSFORM = 30, ON_SMOOTH = 34, ON_CLEAR = 47, ON_BEGIN = 48, ON_END = 49, ON_READ_SVG = 115, ON_SVG = 116 };
enum { SVG_ROOT = 7, TAG_REMOVE = 23 };
static const GUID k_context5 = { 0x7836d248, 0x68cc, 0x4df6, { 0xb9, 0xe8, 0xde, 0x99, 0x1b, 0xf6, 0x2e, 0xb7 } };

static ID2D1Factory *d2d(void) {
    static ID2D1Factory *volatile one;
    if (one) return one;
    ID2D1Factory *made = NULL;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, &IID_ID2D1Factory, NULL, (void **)&made))) return NULL;
    if (InterlockedCompareExchangePointer((void *volatile *)&one, made, NULL)) DROP(made);
    return one;
}

// Something to draw on, `w` x `h` and clear.
typedef struct { IWICImagingFactory *f; IWICBitmap *bitmap; IUnknown *on; } Canvas;

static void end_canvas(Canvas *c) { DROP(c->on), DROP(c->bitmap), DROP(c->f); }

static bool begin_canvas(Canvas *c, uint32_t w, uint32_t h) {
    const D2D1_RENDER_TARGET_PROPERTIES how = { .type = D2D1_RENDER_TARGET_TYPE_SOFTWARE, .pixelFormat = { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, .dpiX = 96, .dpiY = 96 };
    *c = (Canvas){ .f = wic() };
    if (c->f && d2d() && SUCCEEDED(IWICImagingFactory_CreateBitmap(c->f, w, h, &GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &c->bitmap))
        && SUCCEEDED(CALL(d2d(), FACTORY_ON_BITMAP, (void *, IWICBitmap *, const D2D1_RENDER_TARGET_PROPERTIES *, IUnknown **), c->bitmap, &how, &c->on))) return true;
    end_canvas(c);
    return false;
}

static void begin_drawing(Canvas *c) {
    ((void(STDMETHODCALLTYPE *)(void *))((Com *)c->on)->does[ON_BEGIN])(c->on);
    TELL(c->on, ON_CLEAR, (void *, const D2D1_COLOR_F *), &(D2D1_COLOR_F){});
}

static bool end_drawing(Canvas *c) { return SUCCEEDED(CALL(c->on, ON_END, (void *, void *, void *), NULL, NULL)); }

static uint8_t *canvas_pixels(Canvas *c, uint32_t w, uint32_t h) {
    uint8_t *px = malloc((size_t)w * h * 4);
    if (px && SUCCEEDED(IWICBitmap_CopyPixels(c->bitmap, NULL, w * 4, w * h * 4, px))) return px;
    free(px);
    return NULL;
}

// The value of `name` in the tag from `tag` to `end`, or NULL.
static const char *said_in(const char *tag, const char *end, const char *name) {
    const size_t n = strlen(name);
    for (const char *at = tag; at + n + 3 < end; at++) {
        if (!strchr(" \t\r\n", *at) || strncmp(at + 1, name, n)) continue;
        const char *is = at + 1 + n;
        while (is < end && strchr(" \t\r\n=", *is)) is++;
        if (is < end && (*is == '"' || *is == '\'')) return is + 1;
    }
    return NULL;
}

// A length in dots, or 0 for a share of something else.
static double dots_in(const char *at) {
    if (!at) return 0;
    const char *from = at;
    const double n = number(&at);
    return at == from || !strchr("\"'p ", *at) ? 0 : n;
}

// Draws the SVG in `bytes`, at most `side` pixels large, or as large as the box with 0. Direct2D knows neither styles nor text.
static bool draw_svg(const Box *b, const uint8_t *bytes, size_t len, uint32_t side, uint8_t *out, uint32_t *w, uint32_t *h) {
    const char *text = (const char *)bytes, *tag = memmem(text, len, "<svg", 4), *end = tag ? memchr(tag, '>', len - (size_t)(tag - text)) : NULL;
    if (!end || memmem(bytes, len, "<style", 6)) return false;
    const char *view = said_in(tag, end, "viewBox");
    double sw = dots_in(said_in(tag, end, "width")), sh = dots_in(said_in(tag, end, "height")), vw = 0, vh = 0;
    if (view) number(&view), number(&view), vw = number(&view), vh = number(&view);
    if (sw <= 0 || sh <= 0) sw = vw, sh = vh;
    if (!(sw > 0) || !(sh > 0)) return false;
    // Its own size says nothing about how large it may be.
    Box any = *b;
    any.grow = 1e6f;
    if (side) any.w = any.h = side;
    fit(&any, sw, sh, w, h);
    Canvas c;
    if (*w > b->w || *h > b->h || !begin_canvas(&c, *w, *h)) return false;
    IUnknown *dc = NULL, *doc = NULL, *root = NULL;
    IStream *stream = SHCreateMemStream(bytes, (UINT)len);
    uint8_t *px = NULL;
    bool ok = stream && SUCCEEDED(IUnknown_QueryInterface(c.on, &k_context5, (void **)&dc))
        && SUCCEEDED(CALL(dc, ON_READ_SVG, (void *, IStream *, D2D1_SIZE_F, IUnknown **), stream, ((D2D1_SIZE_F){ (float)*w, (float)*h }), &doc));
    if (ok) {
        // With a view of its own it fills what it gets. Without one it is drawn as it is, and made larger.
        D2D1_MATRIX_3X2_F by = { ._11 = 1, ._22 = 1 };
        TELL(doc, SVG_ROOT, (void *, IUnknown **), &root);
        if (root && vw > 0) CALL(root, TAG_REMOVE, (void *, const wchar_t *), L"width"), CALL(root, TAG_REMOVE, (void *, const wchar_t *), L"height");
        else by._11 = (float)(*w / sw), by._22 = (float)(*h / sh);
        begin_drawing(&c);
        TELL(c.on, ON_TRANSFORM, (void *, const D2D1_MATRIX_3X2_F *), &by);
        TELL(dc, ON_SVG, (void *, IUnknown *), doc);
        ok = end_drawing(&c) && (px = canvas_pixels(&c, *w, *h));
    }
    if (ok) straight(px, (size_t)*w * 4, *w, *h, place(b, *w, *h, out), (size_t)b->w * 4);
    free(px);
    DROP(root), DROP(doc), DROP(dc), DROP(stream);
    end_canvas(&c);
    return ok;
}

static bool in_row(const Box *b) { return b->w == b->h && (float)b->w <= TILE_SIDE * b->scale + 1; }

// The picture of an extension, which can be a drawing, or a sign in one color: that is small, in the middle and in our ink.
static bool draw_open(const Box *b, const uint8_t *bytes, size_t len, uint32_t ink, uint8_t *out, uint32_t *w, uint32_t *h) {
    const double most = 40e6;
    const size_t count = (size_t)b->w * b->h;
    const uint32_t side = (uint32_t)lround(sign_side(b->w / b->scale, b->h / b->scale) * b->scale);
    const bool drawing = is_drawing(bytes, len);
    if (!drawing && is_like_drawing(bytes, len)) return false;
    if (!(drawing ? draw_svg(b, bytes, len, 0, out, w, h) : draw_picture(NULL, bytes, len, most, b, out, w, h))) return false;
    if (drawing ? !is_sign(out, count) : !is_mark(out, b->w, b->h)) return true;
    memset(out, 0, count * 4);
    if (drawing) {
        if (!draw_svg(b, bytes, len, side, out, w, h)) return false;
    } else {
        const Box less = { side, side, b->grow, b->scale, 0 };
        uint8_t *px = calloc(1, room_of(&less));
        const bool ok = px && side <= b->w && side <= b->h && draw_picture(NULL, bytes, len, most, &less, px, w, h);
        for (uint32_t y = 0; ok && y < side; y++) memcpy(place(b, side, side, out) + (size_t)y * b->w * 4, px + (size_t)y * side * 4, (size_t)side * 4);
        free(px);
        if (!ok) return false;
    }
    in_ink(out, count, ink);
    if (in_row(b)) put_on_tile(out, b->w, b->scale, is_dark_ink(ink));
    // Its corners are its own.
    *w = *h = 0;
    return true;
}

// --- Emoji

typedef struct { void *face; float size; UINT32 count; const UINT16 *glyphs; const float *wide; const void *offsets; BOOL sideways; UINT32 level; } GlyphRun;
enum { FACTORY_FORMAT = 15, FACTORY_LAYOUT = 18, LAYOUT_DRAW = 58, FACE2_IS_COLOR = 30 };
static const GUID k_dwrite = { 0xb859ee5a, 0xd838, 0x4b5b, { 0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48 } };
static const GUID k_face2 = { 0xd8b768ff, 0x64bc, 0x4e66, { 0x98, 0x2b, 0xec, 0x8e, 0x87, 0xf6, 0x93, 0xf7 } };
HRESULT WINAPI DWriteCreateFactory(int kind, REFIID iid, IUnknown **out);

// Hears which glyphs of which fonts a text is made of.
typedef struct { void **does; float wide; unsigned stands; bool missing, plain; } Hearer;

static const GUID k_snapping = { 0xeaf3a2da, 0xecf4, 0x4d24, { 0xb6, 0x44, 0xb3, 0x4f, 0x68, 0x42, 0x02, 0x4b } };
static const GUID k_renderer = { 0xef8a8135, 0x5cc6, 0x45fe, { 0x88, 0x25, 0xc5, 0xa0, 0x72, 0x4e, 0xb8, 0x19 } };
// A newer kind of renderer would be called at places that this one does not have.
static HRESULT STDMETHODCALLTYPE hearer_is(Hearer *h, REFIID iid, void **out) {
    const bool is = IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &k_snapping) || IsEqualGUID(iid, &k_renderer);
    *out = is ? h : NULL;
    return is ? S_OK : E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE hearer_counts(Hearer *h) { (void)h; return 1; }
static HRESULT STDMETHODCALLTYPE hearer_snaps(Hearer *h, void *c, BOOL *off) { (void)h, (void)c; *off = FALSE; return S_OK; }
static HRESULT STDMETHODCALLTYPE hearer_turns(Hearer *h, void *c, float *m) { (void)h, (void)c; memcpy(m, (float[]){ 1, 0, 0, 1, 0, 0 }, 6 * sizeof *m); return S_OK; }
static HRESULT STDMETHODCALLTYPE hearer_scale(Hearer *h, void *c, float *by) { (void)h, (void)c; *by = 1; return S_OK; }
static HRESULT STDMETHODCALLTYPE hearer_run(Hearer *h, void *c, float x, float y, int mode, const GlyphRun *r, const void *about, IUnknown *effect) {
    (void)c, (void)x, (void)y, (void)mode, (void)about, (void)effect;
    IUnknown *face = NULL;
    bool color = false;
    if (SUCCEEDED(IUnknown_QueryInterface((IUnknown *)r->face, &k_face2, (void **)&face))) color = ((BOOL(STDMETHODCALLTYPE *)(void *))((Com *)face)->does[FACE2_IS_COLOR])(face);
    DROP(face);
    for (UINT32 i = 0; i < r->count; i++) {
        h->missing |= !r->glyphs[i];
        h->wide += r->wide[i];
        h->stands += r->wide[i] > 0;
    }
    h->plain |= r->count && !color;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE hearer_line(Hearer *h, void *c, float x, float y, const void *line, IUnknown *effect) { (void)h, (void)c, (void)x, (void)y, (void)line, (void)effect; return S_OK; }
static HRESULT STDMETHODCALLTYPE hearer_thing(Hearer *h, void *c, float x, float y, void *thing, BOOL side, BOOL right, IUnknown *effect) { (void)h, (void)c, (void)x, (void)y, (void)thing, (void)side, (void)right, (void)effect; return S_OK; }
static void *k_hearer[] = { hearer_is, hearer_counts, hearer_counts, hearer_snaps, hearer_turns, hearer_scale, hearer_run, hearer_line, hearer_line, hearer_thing };

static IUnknown *text_layout(const wchar_t *font, const wchar_t *text, float size) {
    static IUnknown *f;
    IUnknown *format = NULL, *layout = NULL;
    if (!f && FAILED(DWriteCreateFactory(0, &k_dwrite, &f))) return f = NULL;
    if (FAILED(CALL(f, FACTORY_FORMAT, (void *, const wchar_t *, void *, int, int, int, float, const wchar_t *, IUnknown **), font, NULL, 400, 0, 5, size, L"", &format))) return NULL;
    (void)CALL(f, FACTORY_LAYOUT, (void *, const wchar_t *, UINT32, IUnknown *, float, float, IUnknown **), text, (UINT32)wcslen(text), format, size * 40, size * 4, &layout);
    DROP(format);
    return layout;
}

static Hearer heard_of(const wchar_t *font, const wchar_t *text) {
    Hearer h = { .does = k_hearer, .missing = true };
    IUnknown *layout = *text ? text_layout(font, text, 32) : NULL;
    if (layout) {
        h.missing = false;
        if (FAILED(CALL(layout, LAYOUT_DRAW, (void *, void *, void *, float, float), NULL, &h, 0, 0))) h.missing = true;
        DROP(layout);
    }
    return h;
}

#define EMOJI_FONT L"Segoe UI Emoji"

// Whether `text` is one picture here. What Windows does not have as a whole comes out as its parts, side by side.
static bool one_picture(const wchar_t *text) {
    static float one;
    if (!one) one = heard_of(EMOJI_FONT, L"\U0001F600").wide;
    const Hearer h = heard_of(EMOJI_FONT, text);
    // The font leaves out the flags of countries, and has two letters in their place.
    const bool letters = text[0] == 0xD83C && text[1] >= 0xDDE6 && text[1] <= 0xDDFF;
    return !h.missing && !h.plain && h.wide > 0 && h.wide <= one * 1.3f && !(letters && h.stands > 1);
}

static bool draw_text(Canvas *c, const wchar_t *text, float size, float at) {
    IUnknown *layout = text_layout(EMOJI_FONT, text, size);
    IUnknown *ink = NULL;
    if (!layout) return false;
    begin_drawing(c);
    TELL(c->on, ON_SMOOTH, (void *, int), D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    if (SUCCEEDED(CALL(c->on, ON_BRUSH, (void *, const D2D1_COLOR_F *, void *, IUnknown **), (&(D2D1_COLOR_F){ 0, 0, 0, 1 }), NULL, &ink)))
        TELL(c->on, ON_LAYOUT, (void *, D2D1_POINT_2F, IUnknown *, IUnknown *, int), ((D2D1_POINT_2F){ at, at }), layout, ink, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    const bool ok = end_drawing(c) && ink;
    DROP(ink), DROP(layout);
    return ok;
}

static bool seen_in(const uint8_t *px, uint32_t side, RECT *r) {
    *r = (RECT){ (LONG)side, (LONG)side, 0, 0 };
    for (LONG y = 0; y < (LONG)side; y++) for (LONG x = 0; x < (LONG)side; x++) {
        if (px[((size_t)y * side + (size_t)x) * 4 + 3] < 8) continue;
        r->left = min(r->left, x), r->right = max(r->right, x + 1), r->top = min(r->top, y), r->bottom = y + 1;
    }
    return r->right > r->left;
}

// Draws the emoji `text`, `large` pixels large, in the middle of a square of `side` pixels.
static bool draw_emoji(const wchar_t *text, float large, uint32_t side, uint8_t *out) {
    if (!(large >= 1) || (float)side < large || !one_picture(text)) return false;
    const uint32_t room = (uint32_t)(large * 3) + 8;
    Canvas c;
    RECT seen = {};
    if (!begin_canvas(&c, room, room)) return false;
    // The font's own size is not that of its pictures, so the first round only measures.
    uint8_t *px = NULL;
    float size = large;
    bool ok = true;
    for (int turn = 0; ok && turn < 2; turn++) {
        free(px), px = NULL;
        ok = draw_text(&c, text, size, large / 2) && (px = canvas_pixels(&c, room, room)) && seen_in(px, room, &seen);
        if (ok && !turn) size = large * large / (float)max(seen.right - seen.left, seen.bottom - seen.top);
    }
    if (ok) {
        const uint32_t w = min((uint32_t)(seen.right - seen.left), side), h = min((uint32_t)(seen.bottom - seen.top), side);
        const Box b = { .w = side, .h = side };
        straight(px + ((size_t)seen.top * room + (size_t)seen.left) * 4, (size_t)room * 4, w, h, place(&b, w, h, out), (size_t)side * 4);
    }
    free(px);
    end_canvas(&c);
    return ok;
}
