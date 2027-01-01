// What a picture says about itself, and copies of it that are smaller or of another kind, for extensions. A process beside Bloodcast does it
// with the Windows Imaging Component and ends: a picture can be made to break what reads it. Only talk.c includes this.
#pragma once
#include "places.h"
#include "../dots.h"
#include "../linux/exif.h"
#include <fcntl.h>
#include <io.h>
#include <math.h>
#include <wincodec.h>

#define MOST_DOTS 200000000.0
enum { ALTERED_PARTS = 10 };

static const struct { const GUID *id; const char *name; } picture_kinds[] = {
    { &GUID_ContainerFormatPng, "png" }, { &GUID_ContainerFormatJpeg, "jpeg" }, { &GUID_ContainerFormatTiff, "tiff" }, { &GUID_ContainerFormatGif, "gif" }, { &GUID_ContainerFormatHeif, "heic" },
    { &GUID_ContainerFormatBmp, "bmp" }, { &GUID_ContainerFormatIco, "ico" }, { &GUID_ContainerFormatWebp, "webp" }, { &GUID_ContainerFormatDds, "dds" }, { &GUID_ContainerFormatWmp, "jxr" },
};

static void in_json(const char *text) {
    putchar('"');
    for (const unsigned char *c = (const unsigned char *)text; *c; c++) {
        if (*c < 32) printf("\\u%04x", *c);
        else { if (*c == '"' || *c == '\\') putchar('\\'); putchar(*c); }
    }
    putchar('"');
}

// Writes the dots, four bytes each, as a picture of this kind. Returns what it is made of, for the caller to release, or NULL.
static IStream *picture_as(IWICImagingFactory *wic, const char *kind, BYTE *dots, UINT w, UINT h, int quality) {
    const GUID *id = NULL;
    for (size_t i = 0; i < 5; i++) if (!strcmp(kind, picture_kinds[i].name)) id = picture_kinds[i].id;
    IWICBitmap *bitmap = NULL;
    IWICBitmapEncoder *to = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    IPropertyBag2 *bag = NULL;
    IWICPalette *colors = NULL;
    IWICFormatConverter *few = NULL;
    IStream *out = NULL;
    IWICBitmapSource *from = NULL;
    const bool jpeg = !strcmp(kind, "jpeg"), gif = !strcmp(kind, "gif");
    WICPixelFormatGUID as = jpeg ? GUID_WICPixelFormat24bppBGR : gif ? GUID_WICPixelFormat8bppIndexed : GUID_WICPixelFormat32bppBGRA;
    HRESULT how = id ? IWICImagingFactory_CreateBitmapFromMemory(wic, w, h, &GUID_WICPixelFormat32bppBGRA, w * 4, w * h * 4, dots, &bitmap) : E_FAIL;
    if (SUCCEEDED(how)) how = CreateStreamOnHGlobal(NULL, TRUE, &out);
    if (SUCCEEDED(how)) how = IWICImagingFactory_CreateEncoder(wic, id, NULL, &to);
    if (SUCCEEDED(how)) how = IWICBitmapEncoder_Initialize(to, out, WICBitmapEncoderNoCache);
    if (SUCCEEDED(how)) how = IWICBitmapEncoder_CreateNewFrame(to, &frame, &bag);
    if (SUCCEEDED(how) && (jpeg || !strcmp(kind, "heic"))) {
        PROPBAG2 name = { .pstrName = (wchar_t *)L"ImageQuality" };
        VARIANT value = { .vt = VT_R4, .fltVal = (float)quality / 100 };
        how = IPropertyBag2_Write(bag, 1, &name, &value);
    }
    if (SUCCEEDED(how)) how = IWICBitmapFrameEncode_Initialize(frame, bag);
    if (SUCCEEDED(how)) how = IWICBitmapFrameEncode_SetSize(frame, w, h);
    if (SUCCEEDED(how)) how = IWICBitmapFrameEncode_SetPixelFormat(frame, &as);
    from = (IWICBitmapSource *)bitmap;
    if (SUCCEEDED(how) && gif) {
        how = IWICImagingFactory_CreatePalette(wic, &colors);
        if (SUCCEEDED(how)) how = IWICPalette_InitializeFromBitmap(colors, from, 256, TRUE);
        if (SUCCEEDED(how)) how = IWICImagingFactory_CreateFormatConverter(wic, &few);
        if (SUCCEEDED(how)) how = IWICFormatConverter_Initialize(few, from, &GUID_WICPixelFormat8bppIndexed, WICBitmapDitherTypeErrorDiffusion, colors, 50, WICBitmapPaletteTypeCustom);
        if (SUCCEEDED(how)) how = IWICBitmapFrameEncode_SetPalette(frame, colors);
        if (SUCCEEDED(how)) from = (IWICBitmapSource *)few;
    }
    if (SUCCEEDED(how)) how = IWICBitmapFrameEncode_WriteSource(frame, from, NULL);
    if (SUCCEEDED(how)) how = IWICBitmapFrameEncode_Commit(frame);
    if (SUCCEEDED(how)) how = IWICBitmapEncoder_Commit(to);
    if (few) IWICFormatConverter_Release(few);
    if (colors) IWICPalette_Release(colors);
    if (bag) IPropertyBag2_Release(bag);
    if (frame) IWICBitmapFrameEncode_Release(frame);
    if (to) IWICBitmapEncoder_Release(to);
    if (bitmap) IWICBitmap_Release(bitmap);
    if (FAILED(how) && out) IStream_Release(out), out = NULL;
    return out;
}

// The ten parts, a line each, are where the picture is and the way to it, the folder of the extension, how wide and high it may be, the
// kind, how good, where the copy goes, its name, and `new` for one that goes next to it (native/altered.h).
static int alter_picture(void) {
    _setmode(_fileno(stdin), _O_BINARY), _setmode(_fileno(stdout), _O_BINARY);
    static char asked[40000];
    size_t got = fread(asked, 1, sizeof asked - 1, stdin);
    const char *p[ALTERED_PARTS];
    int count = 0;
    for (char *at = asked; count < ALTERED_PARTS && at <= asked + got; count++) {
        p[count] = at;
        char *end = strchr(at, '\n');
        at = end ? (*end = 0, end + 1) : asked + got + 1;
    }
    if (count != ALTERED_PARTS) return 1;
    const int most_w = atoi(p[3]), most_h = atoi(p[4]), quality = atoi(p[6]);
    const char *kind = p[5], *folder = p[7], *name = p[8];
    const bool beside = !strcmp(p[9], "new");
    if (most_w < 0 || most_h < 0 || strchr(name, '/') || *name == '.' || (*folder && !*name)) return 1;
    int64_t len = 0;
    HANDLE file = file_to_send(p[0], p[1], p[2], &len);
    BYTE *bytes = file && len > 0 ? malloc((size_t)len) : NULL;
    DWORD n = 0;
    IWICImagingFactory *wic = NULL;
    IWICStream *stream = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    GUID format;
    UINT wide = 0, high = 0, frames = 0;
    if (!bytes || !ReadFile(file, bytes, (DWORD)len, &n, NULL) || n != len || FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED)) ||
        FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&wic)) || FAILED(IWICImagingFactory_CreateStream(wic, &stream)) ||
        FAILED(IWICStream_InitializeFromMemory(stream, bytes, n)) || FAILED(IWICImagingFactory_CreateDecoderFromStream(wic, (IStream *)stream, NULL, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(IWICBitmapDecoder_GetContainerFormat(decoder, &format)) || FAILED(IWICBitmapDecoder_GetFrameCount(decoder, &frames)) || FAILED(IWICBitmapDecoder_GetFrame(decoder, 0, &frame)) || FAILED(IWICBitmapFrameDecode_GetSize(frame, &wide, &high)) ||
        !wide || !high || (double)wide * high > MOST_DOTS) return 1;
    const char *has = "";
    for (size_t i = 0; i < sizeof picture_kinds / sizeof *picture_kinds; i++) if (IsEqualGUID(&format, picture_kinds[i].id)) has = picture_kinds[i].name;
    // It may lie on its side or on its head.
    int turned = 1;
    IWICMetadataQueryReader *said = NULL;
    if (SUCCEEDED(IWICBitmapFrameDecode_GetMetadataQueryReader(frame, &said))) {
        static const wchar_t *const places[] = { L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}" };
        for (int i = 0; i < 2; i++) {
            PROPVARIANT v = {};
            if (SUCCEEDED(IWICMetadataQueryReader_GetMetadataByName(said, places[i], &v)) && v.vt == VT_UI2) turned = v.uiVal;
            PropVariantClear(&v);
        }
        IWICMetadataQueryReader_Release(said);
    }
    if (turned > 4) { UINT was = wide; wide = high, high = was; }
    if (!*folder) {
        printf("{\"width\":%u,\"height\":%u,\"size\":%lld,\"format\":\"%s\",\"frames\":%u", wide, high, (long long)len, has, frames);
        exif_write(bytes, (size_t)len, stdout);
        printf("}");
        return fflush(stdout) ? 1 : 0;
    }
    if (!dots_fit(wide, high, 8)) return 1;
    if (!*kind) kind = !strcmp(has, "jpeg") || !strcmp(has, "tiff") || !strcmp(has, "gif") || !strcmp(has, "heic") ? has : "png";
    double scale = fmin(1, fmin(most_w ? (double)most_w / wide : 1, most_h ? (double)most_h / high : 1));
    UINT w = (UINT)fmax(1, lround(wide * scale)), h = (UINT)fmax(1, lround(high * scale));
    IWICBitmapSource *from = NULL;
    static const WICBitmapTransformOptions ways[] = { 0, 0, WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate180, WICBitmapTransformFlipVertical, WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate90, WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate270 };
    IWICBitmap *held = NULL;
    IWICBitmapFlipRotator *turner = NULL;
    IWICBitmapScaler *scaler = NULL;
    if (FAILED(WICConvertBitmapSource(&GUID_WICPixelFormat32bppBGRA, (IWICBitmapSource *)frame, &from))) return 1;
    if (turned > 1 && turned < 9) {
        if (FAILED(IWICImagingFactory_CreateBitmapFromSource(wic, from, WICBitmapCacheOnLoad, &held)) || FAILED(IWICImagingFactory_CreateBitmapFlipRotator(wic, &turner)) || FAILED(IWICBitmapFlipRotator_Initialize(turner, (IWICBitmapSource *)held, ways[turned]))) return 1;
        from = (IWICBitmapSource *)turner;
    }
    if (scale < 1) {
        if (FAILED(IWICImagingFactory_CreateBitmapScaler(wic, &scaler)) || FAILED(IWICBitmapScaler_Initialize(scaler, from, w, h, WICBitmapInterpolationModeFant))) return 1;
        from = (IWICBitmapSource *)scaler;
    }
    size_t all = (size_t)w * h * 4;
    BYTE *dots = malloc(all);
    if (!dots || FAILED(IWICBitmapSource_CopyPixels(from, NULL, w * 4, (UINT)all, dots))) return 1;
    // No kind that can't be seen through gets black where nothing was.
    if (!strcmp(kind, "jpeg")) for (size_t i = 0; i < all; i += 4) {
        unsigned a = dots[i + 3];
        for (int k = 0; k < 3; k++) dots[i + k] = (BYTE)((dots[i + k] * a + 255 * (255 - a) + 127) / 255);
        dots[i + 3] = 255;
    }
    IStream *copy = picture_as(wic, kind, dots, w, h, quality);
    HGLOBAL mem = NULL;
    STATSTG st;
    if (!copy || FAILED(GetHGlobalFromStream(copy, &mem)) || FAILED(IStream_Stat(copy, &st, STATFLAG_NONAME))) return 1;
    size_t size = (size_t)st.cbSize.QuadPart;
    const void *data = GlobalLock(mem);
    HANDLE dir = folder_at(folder);
    char *called = NULL;
    if (!data || !dir) return 1;
    if (beside) {
        char full[1024];
        snprintf(full, sizeof full, "%s.%s", name, !strcmp(kind, "jpeg") ? "jpg" : kind);
        wchar_t temp[48], *wanted = wide_of(full);
        HANDLE to = wanted ? begin_file(dir, temp) : NULL;
        if (!to) return 1;
        if (write_all(to, data, size)) called = name_anew(to, wanted);
        if (!called) { drop_file(to); return 1; }
        CloseHandle(to);
    } else {
        wchar_t *wanted = wide_of(name);
        if (!wanted || !keep_file(dir, wanted, data, size)) return 1;
        called = _strdup(name);
    }
    char path[4096];
    if (beside) snprintf(path, sizeof path, "%s/%s", folder, called);
    printf("{\"file\":");
    in_json(beside ? path : called);
    printf(",\"format\":\"%s\",\"width\":%u,\"height\":%u,\"size\":%zu,\"was\":%lld}", kind, w, h, size, (long long)len);
    return fflush(stdout) ? 1 : 0;
}
