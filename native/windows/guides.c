// The guides on Windows: lines over what the search draws, for whoever works on Bloodcast. ../mac/guides.m says more, and
// ../mac/guides.inc finds what nearly stands in one line. No download has it: to build it in, list this file in package.blood and
// turn on GUIDES in src/app/guides.blood. The pictures and list.txt go to the folder in BLOODCAST_GUIDES.
#include "host.h"
#include <shlobj.h>
#include <wincodec.h>
#undef near
#undef far
#undef small
#undef FAR
#include "../mac/guides.inc"

#define DROP(p) do { if (p) ((IUnknown *)(p))->lpVtbl->Release((IUnknown *)(p)); (p) = NULL; } while (0)
#define WIDE 760
#define HIGH 500
// Letters are measured this many times as large.
#define FINE 16

static Guides g_search;

typedef struct { float l, t, r, b; } Edges;
// What can be seen of each picture, in parts of its size, and its name.
typedef struct { uint64_t image; Edges ink; char name[48]; } Picture;
static Picture *pictures;
static size_t picture_count, picture_room;

static Picture *picture_of(uint64_t image) {
    for (size_t i = 0; i < picture_count; i++) if (pictures[i].image == image) return &pictures[i];
    return NULL;
}

void bloodcast_guide_picture(uint64_t image, uint64_t wide, uint64_t tall, uint64_t least, const uint8_t *name, size_t len, const uint8_t *px, size_t size) {
    if (!wide || !tall || wide > 65535 || tall > 65535 || size < wide * tall * 4) return;
    Picture *p = picture_of(image);
    if (!p) {
        if (picture_count == picture_room) {
            Picture *grown = realloc(pictures, (picture_room + 64) * 2 * sizeof *grown);
            if (!grown) return;
            pictures = grown, picture_room = (picture_room + 64) * 2;
        }
        p = &pictures[picture_count++];
    }
    *p = (Picture){ .image = image, .ink = { 1, 1, 0, 0 } };
    for (uint64_t y = 0; y < tall; y++) for (uint64_t x = 0; x < wide; x++) if (px[(y * wide + x) * 4 + 3] >= least) {
        p->ink.l = fminf(p->ink.l, (float)x / (float)wide), p->ink.r = fmaxf(p->ink.r, (float)(x + 1) / (float)wide);
        p->ink.t = fminf(p->ink.t, (float)y / (float)tall), p->ink.b = fmaxf(p->ink.b, (float)(y + 1) / (float)tall);
    }
    size_t from = len;
    while (from && name[from - 1] != '/') from--;
    snprintf(p->name, sizeof p->name, "%.*s", (int)(len - from), (const char *)name + from);
}

// --- What is in a frame

// What a font and a line of it measure, in points.
typedef struct { float up, down, cap, side, width; Edges ink; } Letters;

static Letters measure(const wchar_t *text, int face, float pt) {
    static HDC dc;
    static const int weights[] = { 400, 500, 600, 700, 400, 300, 400 };
    static const MAT2 as_is = { .eM11 = { .value = 1 }, .eM22 = { .value = 1 } };
    if (!dc) dc = CreateCompatibleDC(NULL);
    HFONT font = CreateFontW(-(int)lroundf(pt * FINE), 0, 0, 0, weights[face >= 0 && face < 7 ? face : 0], 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, 0, ANTIALIASED_QUALITY, 0, face == 4 ? L"Consolas" : L"Segoe UI");
    HGDIOBJ was = SelectObject(dc, font);
    TEXTMETRICW is = {};
    GLYPHMETRICS h = {}, one;
    SIZE size = {};
    GetTextMetricsW(dc, &is);
    GetTextExtentPoint32W(dc, text, (int)wcslen(text), &size);
    GetGlyphOutlineW(dc, L'H', GGO_METRICS, &h, 0, NULL, &as_is);
    Letters l = { (float)is.tmAscent / FINE, (float)is.tmDescent / FINE, (float)h.gmptGlyphOrigin.y / FINE, (float)h.gmptGlyphOrigin.x / FINE, (float)size.cx / FINE, { 1e9f, 1e9f, -1e9f, -1e9f } };
    float pen = 0;
    for (const wchar_t *c = text; *c; c++) {
        if (GetGlyphOutlineW(dc, *c, GGO_METRICS, &one, 0, NULL, &as_is) == GDI_ERROR) continue;
        if (*c != ' ') {
            l.ink.l = fminf(l.ink.l, (pen + (float)one.gmptGlyphOrigin.x) / FINE), l.ink.r = fmaxf(l.ink.r, (pen + (float)one.gmptGlyphOrigin.x + (float)one.gmBlackBoxX) / FINE);
            l.ink.t = fminf(l.ink.t, -(float)one.gmptGlyphOrigin.y / FINE), l.ink.b = fmaxf(l.ink.b, ((float)one.gmBlackBoxY - (float)one.gmptGlyphOrigin.y) / FINE);
        }
        pen += (float)one.gmCellIncX;
    }
    if (l.ink.r < l.ink.l) l.ink = (Edges){ l.side, -l.cap, l.width - l.side, 0 };
    SelectObject(dc, was);
    DeleteObject(font);
    return l;
}

static void box_in(Thing *t, int kind, const float f[4], Edges ink, float radius) {
    t->kind = kind, t->x = f[0], t->y = f[1], t->w = f[2], t->h = f[3];
    t->l = t->start = ink.l, t->r = t->end = ink.r, t->t = ink.t, t->b = ink.b;
    t->middle = (ink.t + ink.b) / 2, t->base = NAN, t->radius = radius;
}

static bool in_middle(const Guides *g, const Thing *t) {
    float l = t->start, r = t->end;
    for (int i = t->room, first = 1; i >= 0; i = g->rooms[i].parent, first = 0) {
        const Room *in = &g->rooms[i];
        if (in->w <= r - l + 2) continue;
        const float left = l - in->x, right = in->x + in->w - r;
        const bool middle = fabsf(left - right) < 1.2f && left > 1;
        // A picture stands in its own square and words in their own box, and that somewhere.
        if (middle && first && t->kind != THING_BOX) { l = in->x, r = in->x + in->w; continue; }
        return middle && r - l < in->w * 0.85f;
    }
    return false;
}

// The room that something was drawn for has its size. `f` is where that is.
static int room_for(const Guides *g, const bool *button, const float f[4], bool tall_differs) {
    int best = -1, around = -1;
    float least = 1e9f;
    const float x = f[0] + f[2] / 2, y = f[1] + f[3] / 2;
    for (int i = 0; i < g->room_count; i++) {
        const Room *r = &g->rooms[i];
        if (r->w <= 0 || button[i]) continue;
        if (fabsf(r->x - f[0]) < 0.6f && fabsf(r->w - f[2]) < 0.6f && fabsf(r->y + r->h / 2 - y) < 0.6f && (tall_differs || fabsf(r->h - f[3]) < 0.6f)) best = i;
        if (x < r->x || x > r->x + r->w || y < r->y || y > r->y + r->h || r->w * r->h > least) continue;
        least = r->w * r->h, around = i;
    }
    return best >= 0 ? best : around;
}

static void finish_thing(Guides *g, Thing t, const Edges *clips) {
    // Nothing at all means no clip.
    if (t.room >= 0 && clips[t.room].r > clips[t.room].l && clips[t.room].b > clips[t.room].t) {
        const Edges *c = &clips[t.room];
        if (fminf(t.b, c->b) - fmaxf(t.t, c->t) < (t.b - t.t) * 0.6f || fminf(t.r, c->r) - fmaxf(t.l, c->l) < (t.r - t.l) * 0.6f) return;
    }
    t.centered = t.centered || in_middle(g, &t);
    guides_name(g, &t);
    g->things[g->count++] = t;
}

static void words_in(Guides *g, const bool *button, const Edges *clips, const uint8_t *p, const uint8_t *text, size_t text_len) {
    float f[4], shift[2];
    uint32_t from, len;
    uint16_t size;
    memcpy(f, p, 16), memcpy(&from, p + 32, 4), memcpy(&len, p + 36, 4), memcpy(&size, p + 40, 2), memcpy(shift, p + 48, 8);
    wchar_t *said = p[47] < 8 || !len || (size_t)from + len > text_len ? NULL : bc_wide(text + from, len);
    if (!said || wcsspn(said, L" \t\n") == wcslen(said)) return free(said);
    const float pt = (float)size / 16;
    const int align = p[43] & 3;
    const Letters l = measure(said, p[42], pt);
    f[0] += shift[0], f[1] += shift[1];
    Thing t = { .room = room_for(g, button, f, true), .centered = align == 1, .kind = THING_TEXT, .x = f[0], .y = f[1], .w = f[2], .h = f[3], .side = l.side, .lines = f[3] > pt * 2.2f };
    const float wide = fminf(l.width, fmaxf(f[2], 1)), left = f[0] + (align == 1 ? (f[2] - wide) / 2 : align == 2 ? f[2] - wide : 0);
    t.base = t.lines ? f[1] + l.up : p[43] & 4 ? f[1] + (f[3] + l.cap) / 2 : f[1] + (f[3] + l.up - l.down) / 2;
    t.start = left + l.side, t.end = left + wide - l.side, t.middle = t.base - l.cap / 2;
    if (t.lines) t.l = t.start, t.r = t.end, t.t = t.base - l.cap, t.b = fmaxf(t.base, f[1] + f[3] - l.down);
    else t.l = left + l.ink.l, t.r = fminf(left + l.ink.r, left + wide), t.t = t.base + l.ink.t, t.b = t.base + l.ink.b;
    // Whole letters only.
    size_t some = len < sizeof t.text - 1 ? len : sizeof t.text - 1;
    while (some < len && some && (text[from + some] & 0xC0) == 0x80) some--;
    memcpy(t.text, text + from, some);
    for (char *c = t.text; *c; c++) if (*c == '\n' || *c == '\t') *c = ' ';
    free(said);
    finish_thing(g, t, clips);
}

// Half a float's 16 bits, without the compiler's own library, which has no place in a link on Windows. Tiny ones are 0.
static float of_half(uint16_t h) {
    const uint32_t bits = (uint32_t)(h & 0x8000) << 16 | (h & 0x7C00 ? ((uint32_t)(h & 0x7FFF) << 13) + 0x38000000 : 0);
    float f;
    memcpy(&f, &bits, 4);
    return f;
}

// `rects` has eight numbers for each room: its box, and what of the window it can be seen in. `names` has a line for each, with a
// `!` before the name of a button. The rest is what Blood hands to its shell, already turned round, see native/turn.inc.
void bloodcast_guide_frame(uint64_t window, float width, const float *rects, size_t numbers, const uint32_t *parents, size_t rooms, const uint8_t *names, size_t names_len, const uint8_t *text, size_t text_len,
        const uint8_t *quads, size_t quad_count, const uint8_t *runs, size_t run_count, const uint8_t *images, size_t image_count) {
    if (window != 0 || numbers < rooms * 8) return;
    Guides *g = &g_search;
    guides_free(g);
    g->rooms = calloc(rooms + 1, sizeof *g->rooms);
    g->things = calloc(quad_count + run_count + image_count + 1, sizeof *g->things);
    bool *button = calloc(rooms + 1, sizeof *button);
    Edges *clips = calloc(rooms + 1, sizeof *clips);
    if (!g->rooms || !g->things || !button || !clips) return guides_free(g), free(button), free(clips);
    g->room_count = (int)rooms;
    for (size_t i = 0, at = 0; i < rooms; i++) {
        const float *f = rects + i * 8, x = width > 0 ? width - f[4] - f[6] : f[4];
        Room *r = &g->rooms[i];
        *r = (Room){ width > 0 ? width - f[0] - f[2] : f[0], f[1], f[2], f[3], parents[i] < i ? (int)parents[i] : -1, "" };
        clips[i] = (Edges){ x, f[5], x + f[6], f[5] + f[7] };
        size_t end = at;
        while (end < names_len && names[end] != '\n') end++;
        button[i] = at < end && names[at] == '!';
        at += button[i];
        snprintf(r->name, sizeof r->name, "%.*s", (int)(end - at), (const char *)names + at);
        at = end < names_len ? end + 1 : end;
    }
    for (size_t i = 0; i < quad_count; i++) {
        const uint8_t *p = quads + i * 80;
        float f[4];
        uint32_t kind;
        uint16_t radii[4], border[4], fill[4], ink[4];
        memcpy(f, p, 16), memcpy(&kind, p + 32, 4), memcpy(radii, p + 40, 8), memcpy(border, p + 48, 8), memcpy(fill, p + 56, 8), memcpy(ink, p + 64, 8);
        if (!(f[2] > 0 && f[3] > 0) || (kind == 0 && of_half(fill[3]) < 0.002f && !(of_half(border[0]) > 0 && of_half(ink[3]) > 0.002f)) || f[2] * f[3] > 760 * 440) continue;
        Thing t = { .room = room_for(g, button, f, false) };
        box_in(&t, THING_BOX, f, (Edges){ f[0], f[1], f[0] + f[2], f[1] + f[3] }, fminf(of_half(radii[0]), fminf(f[2], f[3]) / 2));
        finish_thing(g, t, clips);
    }
    for (size_t i = 0; i < image_count; i++) {
        const uint8_t *p = images + i * 64;
        float f[4];
        uint32_t image;
        uint16_t tint[4];
        memcpy(f, p, 16), memcpy(tint, p + 48, 8), memcpy(&image, p + 56, 4);
        const Picture *known = picture_of(image);
        const Edges part = known ? known->ink : (Edges){ 0, 0, 1, 1 };
        if (of_half(tint[3]) < 0.05f || part.r <= part.l) continue;
        Thing t = { .room = room_for(g, button, f, false) };
        box_in(&t, THING_ICON, f, (Edges){ f[0] + part.l * f[2], f[1] + part.t * f[3], f[0] + part.r * f[2], f[1] + part.b * f[3] }, 0);
        if (known) strcpy(t.text, known->name);
        finish_thing(g, t, clips);
    }
    for (size_t i = 0; i < run_count; i++) words_in(g, button, clips, runs + i * 64, text, text_len);
    free(button);
    free(clips);
    guides_find(g);
}

// --- Pictures and the list

// A file in the folder of the guides, or NULL without one. To free.
static wchar_t *in_folder(const wchar_t *below, const wchar_t *name) {
    wchar_t folder[MAX_PATH], *path = NULL;
    const DWORD n = GetEnvironmentVariableW(L"BLOODCAST_GUIDES", folder, MAX_PATH);
    if (!n || n >= MAX_PATH || !(path = calloc(1024, sizeof *path))) return NULL;
    for (wchar_t *c = folder; *c; c++) if (*c == L'/') *c = L'\\';
    swprintf(path, 1024, L"%ls\\%ls", folder, below);
    SHCreateDirectoryExW(NULL, path, NULL);
    swprintf(path, 1024, L"%ls\\%ls%ls", folder, below, name);
    return path;
}

static COLORREF color_of(int layer) {
    static const COLORREF all[LAYERS] = { RGB(51, 191, 255), RGB(140, 140, 255), RGB(242, 204, 51), RGB(77, 217, 115), RGB(255, 153, 51), RGB(153, 153, 168) };
    return all[layer];
}

static void line_to(HDC dc, float by, float x, float y, float to_x, float to_y, int wide, COLORREF c) {
    HPEN pen = CreatePen(PS_SOLID, wide, c);
    HGDIOBJ was = SelectObject(dc, pen);
    MoveToEx(dc, (int)lroundf(x * by), (int)lroundf(y * by), NULL);
    LineTo(dc, (int)lroundf(to_x * by), (int)lroundf(to_y * by));
    SelectObject(dc, was);
    DeleteObject(pen);
}

static void draw_guides(const Guides *g, HDC dc, float by) {
    for (int i = 0; i < g->shared_count; i++) {
        const Shared *s = &g->shared[i];
        if (s->layer <= LAYER_ENDS) line_to(dc, by, s->at, s->from - 6, s->at, s->to + 6, 1, color_of(s->layer));
        else line_to(dc, by, s->from, s->at, s->to, s->at, 1, color_of(s->layer));
    }
    SetTextColor(dc, RGB(255, 255, 255));
    HFONT font = CreateFontW(-(int)lroundf(9 * by), 0, 0, 0, 600, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    HGDIOBJ was = SelectObject(dc, font);
    for (int i = g->miss_count - 1; i >= 0; i--) {
        const Miss *m = &g->misses[i];
        const Thing *a = &g->things[m->a], *b = &g->things[m->b];
        const COLORREF c = m->why ? RGB(158, 140, 89) : RGB(255, 41, 92);
        float x = fmaxf(a->r, b->r) + 4, y = fminf(a->t, b->t);
        if (m->layer <= LAYER_ENDS) {
            line_to(dc, by, m->at, y - 5, m->at, fmaxf(a->b, b->b) + 5, 1, c), line_to(dc, by, m->to, y - 5, m->to, fmaxf(a->b, b->b) + 5, 1, c);
            x = fmaxf(m->at, m->to) + 3;
        } else if (m->layer <= LAYER_BASELINES) line_to(dc, by, a->l, m->at, a->r, m->at, 1, c), line_to(dc, by, b->l, m->to, b->r, m->to, 1, c);
        else line_to(dc, by, a->l, a->b + 1, a->r, a->b + 1, 1, c), line_to(dc, by, b->l, b->b, b->r, b->b, 1, c);
        wchar_t off[16];
        SetBkColor(dc, c);
        if (!m->why) TextOutW(dc, (int)(x * by), (int)(y * by), off, swprintf(off, 16, L" %.1f ", m->off));
    }
    SelectObject(dc, was);
    DeleteObject(font);
}

// The picture at `from` with the guides over it, kept at `to`.
static bool draw_over(const Guides *g, const wchar_t *from, const wchar_t *to) {
    IWICImagingFactory *wic = NULL;
    IWICBitmapDecoder *in = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICBitmapSource *as = NULL;
    IWICStream *stream = NULL;
    IWICBitmapEncoder *out = NULL;
    IWICBitmapFrameEncode *page = NULL;
    UINT w = 0, h = 0;
    uint8_t *px = NULL;
    GUID format = GUID_WICPixelFormat32bppBGRA;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    bool ok = SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&wic))
        && SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(wic, from, NULL, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &in)) && SUCCEEDED(IWICBitmapDecoder_GetFrame(in, 0, &frame))
        && SUCCEEDED(WICConvertBitmapSource(&GUID_WICPixelFormat32bppPBGRA, (IWICBitmapSource *)frame, &as)) && SUCCEEDED(IWICBitmapSource_GetSize(as, &w, &h)) && w && h && w < 16384 && h < 16384;
    HDC dc = CreateCompatibleDC(NULL);
    const BITMAPINFO info = { .bmiHeader = { .biSize = sizeof info.bmiHeader, .biWidth = (LONG)w, .biHeight = -(LONG)h, .biPlanes = 1, .biBitCount = 32 } };
    HBITMAP on = ok ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&px, NULL, 0) : NULL;
    ok = on && SUCCEEDED(IWICBitmapSource_CopyPixels(as, NULL, w * 4, w * h * 4, px));
    if (ok) {
        // What can be seen through lies on grey.
        for (size_t i = 0; i < (size_t)w * h * 4; i += 4) for (int k = 0; k < 3; k++) px[i + (size_t)k] = (uint8_t)(px[i + (size_t)k] + 128 * (255 - px[i + 3]) / 255);
        HGDIOBJ was = SelectObject(dc, on);
        draw_guides(g, dc, (float)w / WIDE);
        GdiFlush();
        SelectObject(dc, was);
        for (size_t i = 3; i < (size_t)w * h * 4; i += 4) px[i] = 255;
        ok = SUCCEEDED(IWICImagingFactory_CreateStream(wic, &stream)) && SUCCEEDED(IWICStream_InitializeFromFilename(stream, to, GENERIC_WRITE)) && SUCCEEDED(IWICImagingFactory_CreateEncoder(wic, &GUID_ContainerFormatPng, NULL, &out))
            && SUCCEEDED(IWICBitmapEncoder_Initialize(out, (IStream *)stream, WICBitmapEncoderNoCache)) && SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(out, &page, NULL)) && SUCCEEDED(IWICBitmapFrameEncode_Initialize(page, NULL))
            && SUCCEEDED(IWICBitmapFrameEncode_SetSize(page, w, h)) && SUCCEEDED(IWICBitmapFrameEncode_SetPixelFormat(page, &format)) && SUCCEEDED(IWICBitmapFrameEncode_WritePixels(page, h, w * 4, w * h * 4, px))
            && SUCCEEDED(IWICBitmapFrameEncode_Commit(page)) && SUCCEEDED(IWICBitmapEncoder_Commit(out));
    }
    if (on) DeleteObject(on);
    DeleteDC(dc);
    DROP(page); DROP(out); DROP(stream); DROP(as); DROP(frame); DROP(in); DROP(wic);
    CoUninitialize();
    return ok;
}

// Lays the guides over the picture at `path`, which shows the last frame, and writes down what only nearly stands in one line.
void bloodcast_guide_save(const uint8_t *path, size_t len) {
    static bool begun;
    wchar_t *from = bc_wide_path(path, len), *name = from ? wcsrchr(from, L'\\') : NULL;
    name = name ? name + 1 : from;
    wchar_t *to = from ? in_folder(L"", name) : NULL, *list = to ? in_folder(L"", L"list.txt") : NULL;
    FILE *out = list ? _wfopen(list, begun ? L"ab" : L"wb") : NULL;
    begun = true;
    if (out) {
        int seen[3] = {}, open = 0;
        for (int i = 0; i < g_search.count; i++) seen[g_search.things[i].kind]++;
        for (int i = 0; i < g_search.miss_count; i++) open += !g_search.misses[i].why;
        fprintf(out, "%ls: %d near misses, and %d that are meant to be so, among %d words, %d pictures and %d boxes\n", name, open, g_search.miss_count - open, seen[THING_TEXT], seen[THING_ICON], seen[THING_BOX]);
        for (int i = 0; i < g_search.miss_count; i++) {
            char line[512];
            guides_line(&g_search, &g_search.misses[i], line, sizeof line);
            fprintf(out, "%s%s%s\n", line, g_search.misses[i].why ? "  meant: " : "", g_search.misses[i].why ? g_search.misses[i].why : "");
        }
        fclose(out);
        draw_over(&g_search, from, to);
    }
    free(list), free(to), free(from);
}

// A page of Settings in the words that the settings window takes.
void bloodcast_guide_form(const uint8_t *name, size_t name_len, const uint8_t *text, size_t len) {
    wchar_t *called = bc_wide(name, name_len), *path = called ? in_folder(L"forms\\", called) : NULL;
    FILE *out = path ? _wfopen(path, L"wb") : NULL;
    if (out) fwrite(text, 1, len, out), fclose(out);
    free(path), free(called);
}
