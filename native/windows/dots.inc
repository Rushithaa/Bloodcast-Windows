// Pictures as dots, as PNGs and as the clipboard's bitmaps. Part of clipboard.c.
#include <wincodec.h>

#define LET_GO(x) do { if (x) IUnknown_Release((IUnknown *)(x)); } while (0)

static uint32_t big(const uint8_t *b) { return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3]; }

static bool is_png(const uint8_t *b, size_t len) { return len >= 33 && !memcmp(b, "\211PNG\r\n\032\n", 8) && big(b + 16) && big(b + 20); }

// How a photo is turned upright, by what it says about that.
static const WICBitmapTransformOptions turns[] = {
    WICBitmapTransformRotate0, WICBitmapTransformRotate0, WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate180, WICBitmapTransformFlipVertical,
    WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate90, WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate270,
};

// The dots of a picture: blue, green, red and how much of it is seen. To free. Neither side is longer than `side`, unless that is 0.
static uint8_t *dots_of(const void *bytes, size_t len, UINT side, UINT *w, UINT *h) {
    IWICImagingFactory *f = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICMetadataQueryReader *about = NULL;
    IWICFormatConverter *plain = NULL;
    IWICBitmapScaler *smaller = NULL;
    IWICBitmapFlipRotator *turned = NULL;
    IStream *from = len && len < UINT_MAX ? SHCreateMemStream(bytes, (UINT)len) : NULL;
    uint8_t *out = NULL;
    UINT turn = 1;
    if (!from || FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f))) goto end;
    if (FAILED(IWICImagingFactory_CreateDecoderFromStream(f, from, NULL, WICDecodeMetadataCacheOnDemand, &decoder)) || FAILED(IWICBitmapDecoder_GetFrame(decoder, 0, &frame))) goto end;
    if (FAILED(IWICBitmapFrameDecode_GetSize(frame, w, h)) || !*w || !*h || (uint64_t)*w * *h > MOST_DOTS) goto end;
    if (SUCCEEDED(IWICBitmapFrameDecode_GetMetadataQueryReader(frame, &about))) {
        PROPVARIANT is;
        PropVariantInit(&is);
        if (SUCCEEDED(IWICMetadataQueryReader_GetMetadataByName(about, L"/app1/ifd/{ushort=274}", &is)) && is.vt == VT_UI2) turn = is.uiVal;
        PropVariantClear(&is);
    }
    IWICBitmapSource *last = (IWICBitmapSource *)frame;
    if (side && (*w > side || *h > side)) {
        double by = (double)side / (*w > *h ? *w : *h);
        UINT wide = (UINT)(*w * by), tall = (UINT)(*h * by);
        if (FAILED(IWICImagingFactory_CreateBitmapScaler(f, &smaller)) || FAILED(IWICBitmapScaler_Initialize(smaller, last, wide ? wide : 1, tall ? tall : 1, WICBitmapInterpolationModeFant))) goto end;
        last = (IWICBitmapSource *)smaller;
    }
    if (FAILED(IWICImagingFactory_CreateFormatConverter(f, &plain)) || FAILED(IWICFormatConverter_Initialize(plain, last, &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))) goto end;
    last = (IWICBitmapSource *)plain;
    if (turn > 1 && turn <= 8 && SUCCEEDED(IWICImagingFactory_CreateBitmapFlipRotator(f, &turned)) && SUCCEEDED(IWICBitmapFlipRotator_Initialize(turned, last, turns[turn]))) last = (IWICBitmapSource *)turned;
    if (FAILED(IWICBitmapSource_GetSize(last, w, h))) goto end;
    out = malloc((size_t)*w * *h * 4);
    if (out && FAILED(IWICBitmapSource_CopyPixels(last, NULL, *w * 4, *w * *h * 4, out))) free(out), out = NULL;
end:
    LET_GO(turned); LET_GO(plain); LET_GO(smaller); LET_GO(about); LET_GO(frame); LET_GO(decoder); LET_GO(f); LET_GO(from);
    return out;
}

// Dots as a PNG, to free.
static uint8_t *png_of(uint8_t *dots, UINT w, UINT h, size_t *len) {
    IWICImagingFactory *f = NULL;
    IWICBitmapEncoder *encoder = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    IStream *to = SHCreateMemStream(NULL, 0);
    WICPixelFormatGUID form = GUID_WICPixelFormat32bppBGRA;
    uint8_t *out = NULL;
    STATSTG about;
    LARGE_INTEGER start = {};
    if (!to || FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f))) goto end;
    if (FAILED(IWICImagingFactory_CreateEncoder(f, &GUID_ContainerFormatPng, NULL, &encoder)) || FAILED(IWICBitmapEncoder_Initialize(encoder, to, WICBitmapEncoderNoCache))) goto end;
    if (FAILED(IWICBitmapEncoder_CreateNewFrame(encoder, &frame, NULL)) || FAILED(IWICBitmapFrameEncode_Initialize(frame, NULL)) || FAILED(IWICBitmapFrameEncode_SetSize(frame, w, h))) goto end;
    if (FAILED(IWICBitmapFrameEncode_SetPixelFormat(frame, &form)) || !IsEqualGUID(&form, &GUID_WICPixelFormat32bppBGRA)) goto end;
    if (FAILED(IWICBitmapFrameEncode_WritePixels(frame, h, w * 4, w * h * 4, dots)) || FAILED(IWICBitmapFrameEncode_Commit(frame)) || FAILED(IWICBitmapEncoder_Commit(encoder))) goto end;
    if (FAILED(IStream_Stat(to, &about, STATFLAG_NONAME)) || FAILED(IStream_Seek(to, start, STREAM_SEEK_SET, NULL))) goto end;
    *len = (size_t)about.cbSize.QuadPart;
    out = malloc(*len + 1);
    if (out && FAILED(IStream_Read(to, out, (ULONG)*len))) free(out), out = NULL;
end:
    LET_GO(frame); LET_GO(encoder); LET_GO(f); LET_GO(to);
    return out;
}

// What a bitmap on the clipboard shows, as a PNG to free.
static uint8_t *png_of_bitmap(const uint8_t *dib, size_t size, size_t *len) {
    BITMAPINFOHEADER about;
    if (size < sizeof about || size > UINT_MAX - sizeof(BITMAPFILEHEADER)) return NULL;
    memcpy(&about, dib, sizeof about);
    if (about.biSize < sizeof about || about.biSize > size || about.biWidth <= 0 || !about.biHeight || (uint64_t)about.biWidth * (uint64_t)llabs((int64_t)about.biHeight) > MOST_DOTS) return NULL;
    size_t from = about.biSize;
    // The masks of the oldest kind stand behind its head. 6 is the one that has four of them.
    if (about.biSize == sizeof about) from += about.biCompression == BI_BITFIELDS ? 12 : about.biCompression == 6 ? 16 : 0;
    size_t colors = about.biClrUsed ? about.biClrUsed : about.biBitCount && about.biBitCount <= 8 ? (size_t)1 << about.biBitCount : 0;
    if (colors > 256) return NULL;
    from += colors * sizeof(RGBQUAD);
    if (from > size) return NULL;
    BITMAPFILEHEADER file = { .bfType = 0x4D42, .bfSize = (DWORD)(sizeof file + size), .bfOffBits = (DWORD)(sizeof file + from) };
    uint8_t *all = malloc(sizeof file + size);
    if (!all) return NULL;
    memcpy(all, &file, sizeof file);
    memcpy(all + sizeof file, dib, size);
    UINT w, h;
    uint8_t *dots = dots_of(all, sizeof file + size, 0, &w, &h);
    free(all);
    if (!dots) return NULL;
    // Many apps leave how much is seen at zero and mean all of it.
    size_t n = (size_t)w * h, i = 0;
    while (i < n && !dots[i * 4 + 3]) i++;
    if (i == n) for (i = 0; i < n; i++) dots[i * 4 + 3] = 255;
    uint8_t *png = png_of(dots, w, h, len);
    free(dots);
    return png;
}

// Puts dots on white. `to` may be `from`.
static void whiten(uint8_t *to, const uint8_t *from, size_t n) {
    for (; n--; from += 4, to += 4) {
        uint32_t much = from[3];
        for (int c = 0; c < 3; c++) to[c] = (uint8_t)((from[c] * much + 255 * (255 - much) + 127) / 255);
        to[3] = 255;
    }
}

// Dots as a bitmap for the clipboard, to free: on white, or `clear` with how much of each is seen.
static uint8_t *bitmap_of(const uint8_t *dots, UINT w, UINT h, bool clear, size_t *len) {
    size_t head = clear ? sizeof(BITMAPV5HEADER) : sizeof(BITMAPINFOHEADER), row = (size_t)w * 4;
    uint8_t *out = calloc(1, *len = head + row * h);
    if (!out) return NULL;
    BITMAPV5HEADER about = { .bV5Size = (DWORD)head, .bV5Width = (LONG)w, .bV5Height = (LONG)h, .bV5Planes = 1, .bV5BitCount = 32, .bV5SizeImage = (DWORD)(row * h) };
    if (clear) {
        about.bV5Compression = BI_BITFIELDS;
        about.bV5RedMask = 0xFF0000, about.bV5GreenMask = 0xFF00, about.bV5BlueMask = 0xFF, about.bV5AlphaMask = 0xFF000000;
        about.bV5CSType = LCS_sRGB, about.bV5Intent = LCS_GM_IMAGES;
    }
    memcpy(out, &about, head);
    for (UINT y = 0; y < h; y++) {
        const uint8_t *from = dots + row * (h - 1 - y);
        if (clear) memcpy(out + head + row * y, from, row);
        else whiten(out + head + row * y, from, w);
    }
    return out;
}
