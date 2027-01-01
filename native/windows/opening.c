// The opening on Windows: a window as large as the display, which the shader of ../opening.inc draws by itself. All of it is
// there only while it plays, Direct3D too.
#include "palette.h"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_2.h>
// Words for pointers of old, and of RPC.
#undef near
#undef far
#undef small
#include "../opening.inc"

uint64_t bloodcast_draw_icon(uint64_t kind, uint64_t wait, float box, float pt, float scale, uint32_t ink, const uint8_t *name, size_t len, uint8_t *out, size_t cap);

// Of DirectComposition's first interfaces, which have no header for C, only what is called. The system's own are as long.
typedef struct Composed Composed;
typedef struct { void *unknown[2]; ULONG (WINAPI *Release)(Composed *); void *more[20]; } ComposedCalls;
struct Composed { ComposedCalls *calls; };
enum { DEVICE_COMMIT = 0, DEVICE_TARGET = 3, DEVICE_VISUAL = 4, TARGET_ROOT = 0, VISUAL_TRANSFORM = 5, VISUAL_CONTENT = 12 };
#define CALL(of, which, ...) ((HRESULT (WINAPI *)(Composed *, ##__VA_ARGS__))(of)->calls->more[which])
static const GUID k_composed_device = { 0xC37EA93A, 0xE7AA, 0x450D, { 0xB1, 0x6F, 0x97, 0x46, 0xCB, 0x04, 0x07, 0xF3 } };

#define DROP(p) do { if (p) ((IUnknown *)(p))->lpVtbl->Release((IUnknown *)(p)); (p) = NULL; } while (0)

// --- The words

struct Paper { uint8_t *rgba; int w, h; float scale; };

static void ink_on(Paper *p, int x, int y, uint32_t r, uint32_t g, uint32_t b, uint32_t a) {
    if (x < 0 || y < 0 || x >= p->w || y >= p->h || !a) return;
    uint8_t *at = p->rgba + ((size_t)y * (size_t)p->w + (size_t)x) * 4;
    const uint32_t over[4] = { r, g, b, a };
    for (int i = 0; i < 4; i++) at[i] = (uint8_t)(over[i] + (at[i] * (255 - a) + 127) / 255);
}

// Shaded as the words around it: the paper is dark when they are light.
static float light_ink = 1;

// GDI puts letters on whole pixels. So many times as large, they are as far apart as they were drawn to be.
#define FINER 4

static HFONT font_of(float pixels, int face) {
    static const int weights[] = { 400, 500, 600, 700, 400, 300, 400 };
    LOGFONTW f = { .lfHeight = -(LONG)lroundf(pixels), .lfWeight = weights[face >= 0 && face < 7 ? face : 0], .lfCharSet = DEFAULT_CHARSET, .lfOutPrecision = OUT_TT_PRECIS, .lfQuality = ANTIALIASED_QUALITY };
    wcscpy(f.lfFaceName, face == 4 ? L"Consolas" : L"Segoe UI");
    return CreateFontIndirectW(&f);
}

static float words_width(const char *text, size_t len, float pt, int face) {
    wchar_t *wide = len ? bc_wide(text, len) : NULL;
    HDC dc = wide ? CreateCompatibleDC(NULL) : NULL;
    SIZE size = {};
    if (dc) {
        HFONT font = font_of(pt * 8, face);
        HGDIOBJ was = SelectObject(dc, font);
        GetTextExtentPoint32W(dc, wide, (int)wcslen(wide), &size);
        SelectObject(dc, was);
        DeleteObject(font);
        DeleteDC(dc);
    }
    free(wide);
    return (float)size.cx / 8;
}

static float paper_words(Paper *p, const char *text, float x, float baseline, float pt, int face, float a, int side, float room) {
    wchar_t *wide = *text ? bc_wide(text, strlen(text)) : NULL;
    HDC dc = wide ? CreateCompatibleDC(NULL) : NULL;
    if (!dc) return free(wide), 0;
    const float by = p->scale * FINER;
    HFONT font = font_of(pt * by, face);
    HGDIOBJ font_was = SelectObject(dc, font), was;
    // Large words stand closer together.
    if (pt > 40) SetTextCharacterExtra(dc, (int)lroundf(-0.019f * pt * by));
    SIZE size = {};
    TEXTMETRICW is = {};
    GetTextExtentPoint32W(dc, wide, (int)wcslen(wide), &size);
    GetTextMetricsW(dc, &is);
    const int width = size.cx < (LONG)(room * by) ? size.cx : (int)(room * by);
    // Letters may reach beyond their own room.
    const int beside = (int)(pt * by / 4), left = (int)floorf(x * p->scale - (float)(side == 1 ? width : side == 2 ? width / 2 : 0) / FINER);
    const int top = (int)lroundf(baseline * p->scale) - (is.tmAscent + FINER - 1) / FINER, w = (width + 2 * beside + FINER - 1) / FINER, h = (is.tmHeight + is.tmDescent) / FINER + 2;
    BITMAPINFO info = { .bmiHeader = { .biSize = sizeof info.bmiHeader, .biWidth = w * FINER, .biHeight = -h * FINER, .biPlanes = 1, .biBitCount = 32 } };
    uint8_t *ink = NULL;
    HBITMAP on = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&ink, NULL, 0);
    if (on) {
        was = SelectObject(dc, on);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        const int down = (is.tmAscent + FINER - 1) / FINER * FINER - is.tmAscent;
        RECT box = { beside, down, beside + width + 1, down + is.tmHeight };
        DrawTextW(dc, wide, -1, &box, DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP | (size.cx > width ? DT_END_ELLIPSIS : 0) | (from_right(text) ? DT_RTLREADING : 0));
        GdiFlush();
        for (int row = 0; row < h; row++) for (int col = 0; col < w; col++) {
            uint32_t sum = 0;
            for (int k = 0; k < FINER * FINER; k++) sum += ink[((size_t)(row * FINER + k / FINER) * (size_t)(w * FINER) + (size_t)(col * FINER + k % FINER)) * 4 + 1];
            uint32_t solid = (uint32_t)lroundf((float)sum / (FINER * FINER) * a), shade = (uint32_t)lroundf((float)solid * light_ink);
            ink_on(p, left - beside / FINER + col, top + row, shade, shade, shade, solid);
        }
        SelectObject(dc, was);
        DeleteObject(on);
    }
    SelectObject(dc, font_was);
    DeleteObject(font);
    DeleteDC(dc);
    free(wide);
    return (float)width / by;
}

static void paper_icon(Paper *p, uint64_t kind, const char *name, float pt, uint32_t ink, float x, float y, float box) {
    size_t side = (size_t)lroundf(box * p->scale), cap = side * side * 4;
    uint8_t *rgba = calloc(cap ? cap : 1, 1);
    uint64_t got = rgba ? bloodcast_draw_icon(kind, 300, box, pt, p->scale, ink, (const uint8_t *)name, strlen(name), rgba, cap) : 0;
    // Pictures of files are made elsewhere, in a moment.
    for (int i = 0; got == UINT64_MAX && i < 30; i++) Sleep(8), got = bloodcast_draw_icon(kind, 0, box, pt, p->scale, ink, (const uint8_t *)name, strlen(name), rgba, cap);
    int left = (int)lroundf(x * p->scale - (float)side / 2), top = (int)lroundf(y * p->scale - (float)side / 2);
    for (size_t i = 0; got && got != UINT64_MAX && i < side * side; i++) {
        const uint8_t *c = rgba + i * 4;
        ink_on(p, left + (int)(i % side), top + (int)(i / side), c[0] * c[3] / 255u, c[1] * c[3] / 255u, c[2] * c[3] / 255u, c[3]);
    }
    free(rgba);
}

static uint8_t *paper_pixels(Paper *p) { return p->rgba; }

// --- The graphics

// In points, about what macOS blurs with behind something that takes the whole screen.
#define HAZE 30.0f
#define HAZE_CELL 16

static struct {
    Opening *o;
    HWND window;
    int w, h; // pixels of the display
    float scale, sharp; // pixels to a point, and how many of those are drawn for one of the display
    ID3D11Device *device;
    ID3D11DeviceContext *to;
    IDXGISwapChain1 *chain;
    Composed *composed, *target, *visual;
    ID3D11RenderTargetView *screen;
    ID3D11VertexShader *corners;
    ID3D11PixelShader *paint;
    ID3D11Buffer *numbers;
    ID3D11SamplerState *smooth;
    ID3D11Texture2D *field;
    ID3D11ShaderResourceView *seen[3]; // the liquid, the words, and what is behind out of focus
    int news;
    bool leaving;
    LARGE_INTEGER last;
    float leaves, gone;
} show;

HWND bc_opening_stage(void) { return show.window; }

typedef struct { float u[UNIFORMS][4], size[4], view[4]; } Numbers;

static const char k_before[] =
    "cbuffer Numbers : register(b0) { float4 u[22]; float4 u_size; float4 u_view; };\n"
    "Texture2D<float4> t_field : register(t0); Texture2D<float4> t_paper : register(t1); Texture2D<float4> t_haze : register(t2); SamplerState smooth : register(s0);\n"
    "typedef float2 vec2; typedef float3 vec3; typedef float4 vec4;\n"
    "#define mix lerp\n#define fract frac\n"
    "float2 mak2(float a) { return float2(a, a); } float2 mak2(float a, float b) { return float2(a, b); }\n"
    "float3 mak3(float a) { return float3(a, a, a); } float3 mak3(float a, float b, float c) { return float3(a, b, c); } float3 mak3(float2 a, float b) { return float3(a, b); }\n"
    "float4 mak4(float a) { return float4(a, a, a, a); } float4 mak4(float a, float b, float c, float d) { return float4(a, b, c, d); } float4 mak4(float3 a, float b) { return float4(a, b); }\n"
    "vec4 field_at(vec2 at) { return t_field.SampleLevel(smooth, at, 0); }\n"
    "vec4 paper_at(vec2 at) { return t_paper.SampleLevel(smooth, at / u_size.xy, 0); }\n";
static const char k_after[] =
    "float3 haze(float2 at) {\n" // It is small, so it is drawn with a smooth curve through more of its pixels.
    "    float2 size = u_view.zw, c = at * size - 0.5, i = floor(c), f = c - i, g = 1.0 - f;\n"
    "    float2 a = g * g * g / 6.0, b = (3.0 * f * f * f - 6.0 * f * f + 4.0) / 6.0, d = f * f * f / 6.0, e = 1.0 - a - b - d;\n"
    "    float2 low = a + b, high = e + d, p = (i - 0.5 + b / low) / size, q = (i + 1.5 + d / high) / size;\n"
    "    return (t_haze.SampleLevel(smooth, p, 0).rgb * low.x + t_haze.SampleLevel(smooth, float2(q.x, p.y), 0).rgb * high.x) * low.y\n"
    "        + (t_haze.SampleLevel(smooth, float2(p.x, q.y), 0).rgb * low.x + t_haze.SampleLevel(smooth, q, 0).rgb * high.x) * high.y;\n"
    "}\n"
    "float4 corners(uint i : SV_VertexID) : SV_Position { return float4(i == 2 ? 3.0 : -1.0, i == 1 ? 3.0 : -1.0, 0.0, 1.0); }\n"
    "float4 pixel(float4 on : SV_Position) : SV_Target {\n"
    "    float grain = frac(52.9829189 * frac(dot(on.xy, float2(0.06711056, 0.00583715))));\n"
    "    float4 c = paint(on.xy / u[0].z, grain);\n"
    "    float4 under = u_size.w > 0.0 ? float4(haze(on.xy / u_view.xy) + (grain - 0.5) / 255.0, 1.0) * u_size.w : (float4)0;\n"
    "    return c + under * (1.0 - c.a); }\n";
_Static_assert(UNIFORMS == 22, "the shader has as many");

static void *from_system(const wchar_t *library, const char *call) {
    HMODULE in = LoadLibraryExW(library, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return in ? (void *)GetProcAddress(in, call) : NULL;
}

// The shared shader in Direct3D's language. What makes a vector has another name there than its type.
static char *shader_text(void) {
    char *text = malloc(sizeof k_before + sizeof k_opening + sizeof k_after);
    if (!text) return NULL;
    strcpy(text, k_before);
    char *at = text + sizeof k_before - 1;
    strcpy(at, k_opening);
    for (char *v = at; (v = strstr(v, "vec")); v += 3) if (v[3] >= '2' && v[3] <= '4' && v[4] == '(') memcpy(v, "mak", 3);
    strcat(at, k_after);
    return text;
}

static bool make_shaders(void) {
    typeof(&D3DCompile) compile = (typeof(&D3DCompile))from_system(L"d3dcompiler_47.dll", "D3DCompile");
    char *text = compile ? shader_text() : NULL;
    ID3DBlob *corners = NULL, *paint = NULL, *wrong = NULL;
    bool ok = text && SUCCEEDED(compile(text, strlen(text), "the opening", NULL, NULL, "corners", "vs_4_0", 0, 0, &corners, NULL))
        && SUCCEEDED(compile(text, strlen(text), "the opening", NULL, NULL, "pixel", "ps_4_0", D3DCOMPILE_OPTIMIZATION_LEVEL2, 0, &paint, &wrong))
        && SUCCEEDED(ID3D11Device_CreateVertexShader(show.device, ID3D10Blob_GetBufferPointer(corners), ID3D10Blob_GetBufferSize(corners), NULL, &show.corners))
        && SUCCEEDED(ID3D11Device_CreatePixelShader(show.device, ID3D10Blob_GetBufferPointer(paint), ID3D10Blob_GetBufferSize(paint), NULL, &show.paint));
    if (!ok && wrong) OutputDebugStringA(ID3D10Blob_GetBufferPointer(wrong));
    DROP(corners); DROP(paint); DROP(wrong);
    free(text);
    return ok;
}

static ID3D11ShaderResourceView *picture(const void *pixels, int w, int h, DXGI_FORMAT format, UINT row, ID3D11Texture2D **keep) {
    const D3D11_TEXTURE2D_DESC is = { .Width = (UINT)w, .Height = (UINT)h, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = { 1, 0 }, .BindFlags = D3D11_BIND_SHADER_RESOURCE };
    const D3D11_SUBRESOURCE_DATA from = { .pSysMem = pixels, .SysMemPitch = row };
    ID3D11Texture2D *made = NULL;
    ID3D11ShaderResourceView *seen = NULL;
    if (FAILED(ID3D11Device_CreateTexture2D(show.device, &is, &from, &made))) return NULL;
    ID3D11Device_CreateShaderResourceView(show.device, (ID3D11Resource *)made, NULL, &seen);
    if (keep) *keep = made;
    else DROP(made);
    return seen;
}

// Three boxes one after the other are all but a bell. `step` is from one number of a line to its next one.
static void blur_line(float *at, int count, int step, int reach) {
    float line[4096];
    if (count > 4096 || reach < 1) return;
    for (int turn = 0; turn < 3; turn++) {
        for (int i = 0; i < count; i++) line[i] = at[i * step];
        float sum = 0;
        for (int i = -reach; i <= reach; i++) sum += line[i < 0 ? 0 : i >= count ? count - 1 : i];
        for (int i = 0; i < count; i++) {
            at[i * step] = sum / (float)(2 * reach + 1);
            sum += line[i + reach + 1 >= count ? count - 1 : i + reach + 1] - line[i - reach < 0 ? 0 : i - reach];
        }
    }
}

// What is on the display now, small and out of focus.
static void look_behind(int left, int top, float view[4]) {
    const int w = (show.w + HAZE_CELL - 1) / HAZE_CELL, h = (show.h + HAZE_CELL - 1) / HAZE_CELL;
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);
    BITMAPINFO info = { .bmiHeader = { .biSize = sizeof info.bmiHeader, .biWidth = w, .biHeight = -h, .biPlanes = 1, .biBitCount = 32 } };
    uint8_t *px = NULL;
    HBITMAP on = CreateDIBSection(screen, &info, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    float *all = malloc((size_t)w * (size_t)h * 4 * sizeof *all);
    if (on && all) {
        HGDIOBJ was = SelectObject(dc, on);
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, NULL);
        BOOL seen = StretchBlt(dc, 0, 0, w, h, screen, left, top, show.w, show.h, SRCCOPY);
        GdiFlush();
        for (int i = 0; i < w * h * 4; i++) all[i] = (i & 3) == 3 ? 1 : px[i] / 255.0f;
        // Three boxes that reach r to each side spread by the root of r * (r + 1).
        const int reach = (int)lroundf(HAZE * show.scale / HAZE_CELL - 0.4f);
        for (int c = 0; c < 3; c++) {
            for (int y = 0; y < h; y++) blur_line(all + y * w * 4 + c, w, 4, reach);
            for (int x = 0; x < w; x++) blur_line(all + x * 4 + c, h, w * 4, reach);
        }
        for (int i = 0; i < w * h; i++) { float b = all[i * 4]; all[i * 4] = all[i * 4 + 2], all[i * 4 + 2] = b; }
        if (seen) show.seen[2] = picture(all, w, h, DXGI_FORMAT_R32G32B32A32_FLOAT, (UINT)w * 16, NULL);
        SelectObject(dc, was);
    }
    if (on) DeleteObject(on);
    free(all);
    DeleteDC(dc);
    ReleaseDC(NULL, screen);
    view[2] = (float)w, view[3] = (float)h;
}

static bool put_on_paper(void) {
    Opening *o = show.o;
    // A display half as sharp needs no sharper words.
    o->paper_scale = fminf(show.scale * show.sharp * 1.75f, 8192 / fmaxf(o->paper_w, o->paper_h));
    Paper p = { NULL, (int)ceilf(o->paper_w * o->paper_scale), (int)ceilf(o->paper_h * o->paper_scale), o->paper_scale };
    p.rgba = calloc((size_t)p.w * (size_t)p.h, 4);
    if (!p.rgba) return false;
    light_ink = o->light ? 0.06f : 1;
    opening_draw_words(o, &p);
    show.seen[1] = picture(p.rgba, p.w, p.h, DXGI_FORMAT_R8G8B8A8_UNORM, (UINT)p.w * 4, NULL);
    free(p.rgba);
    // The size in points of what the picture has, which is a little more than was asked for.
    o->paper_w = (float)p.w / o->paper_scale;
    o->paper_h = (float)p.h / o->paper_scale;
    return show.seen[1] != NULL;
}

static bool begin_graphics(void) {
    typeof(&D3D11CreateDevice) make = (typeof(&D3D11CreateDevice))from_system(L"d3d11.dll", "D3D11CreateDevice");
    HRESULT (WINAPI *compose)(IDXGIDevice *, const GUID *, void **) = (HRESULT (WINAPI *)(IDXGIDevice *, const GUID *, void **))from_system(L"dcomp.dll", "DCompositionCreateDevice");
    if (!make || !compose) return false;
    if (FAILED(make(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &show.device, NULL, &show.to))
        && FAILED(make(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &show.device, NULL, &show.to))) return false;
    IDXGIDevice *dxgi = NULL;
    IDXGIAdapter *adapter = NULL;
    IDXGIFactory2 *factory = NULL;
    DXGI_ADAPTER_DESC is = {};
    bool ok = SUCCEEDED(ID3D11Device_QueryInterface(show.device, &IID_IDXGIDevice, (void **)&dxgi)) && SUCCEEDED(IDXGIDevice_GetAdapter(dxgi, &adapter))
        && SUCCEEDED(IDXGIAdapter_GetParent(adapter, &IID_IDXGIFactory2, (void **)&factory));
    if (ok) IDXGIAdapter_GetDesc(adapter, &is);
    // Without a graphics card the processor draws it, and has time for a part of the pixels: Microsoft's own number, and its renderer's.
    show.sharp = is.VendorId == 0x1414 && is.DeviceId == 0x8C ? fminf(1, sqrtf(400000.0f / ((float)show.w * (float)show.h))) : 1;
    const DXGI_SWAP_CHAIN_DESC1 chain = {
        .Width = (UINT)ceilf((float)show.w * show.sharp), .Height = (UINT)ceilf((float)show.h * show.sharp), .Format = DXGI_FORMAT_B8G8R8A8_UNORM, .SampleDesc = { 1, 0 },
        .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, .BufferCount = 2, .Scaling = DXGI_SCALING_STRETCH, .SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, .AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED,
    };
    ID3D11Texture2D *back = NULL;
    const float larger[6] = { 1 / show.sharp, 0, 0, 1 / show.sharp, 0, 0 };
    ok = ok && SUCCEEDED(IDXGIFactory2_CreateSwapChainForComposition(factory, (IUnknown *)show.device, &chain, NULL, &show.chain))
        && SUCCEEDED(IDXGISwapChain1_GetBuffer(show.chain, 0, &IID_ID3D11Texture2D, (void **)&back))
        && SUCCEEDED(ID3D11Device_CreateRenderTargetView(show.device, (ID3D11Resource *)back, NULL, &show.screen))
        && SUCCEEDED(compose(dxgi, &k_composed_device, (void **)&show.composed))
        && SUCCEEDED(CALL(show.composed, DEVICE_TARGET, HWND, BOOL, Composed **)(show.composed, show.window, TRUE, &show.target))
        && SUCCEEDED(CALL(show.composed, DEVICE_VISUAL, Composed **)(show.composed, &show.visual))
        && SUCCEEDED(CALL(show.visual, VISUAL_CONTENT, IUnknown *)(show.visual, (IUnknown *)show.chain))
        && SUCCEEDED(CALL(show.visual, VISUAL_TRANSFORM, const float *)(show.visual, larger))
        && SUCCEEDED(CALL(show.target, TARGET_ROOT, Composed *)(show.target, show.visual))
        && SUCCEEDED(CALL(show.composed, DEVICE_COMMIT)(show.composed));
    DROP(back); DROP(factory); DROP(adapter); DROP(dxgi);
    return ok;
}

static Numbers numbers;

static bool begin(int left, int top) {
    if (!begin_graphics() || !make_shaders() || !put_on_paper()) return false;
    const D3D11_BUFFER_DESC room = { .ByteWidth = sizeof numbers, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER };
    const D3D11_SAMPLER_DESC smooth = { .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX };
    look_behind(left, top, numbers.view);
    show.seen[0] = picture(show.o->field, FIELD_W, FIELD_H, DXGI_FORMAT_R16G16B16A16_FLOAT, FIELD_W * 8, &show.field);
    return show.seen[0] && SUCCEEDED(ID3D11Device_CreateBuffer(show.device, &room, NULL, &show.numbers)) && SUCCEEDED(ID3D11Device_CreateSamplerState(show.device, &smooth, &show.smooth));
}

static bool draw(void) {
    Opening *o = show.o;
    make_field(o);
    if (o->there) ID3D11DeviceContext_UpdateSubresource(show.to, (ID3D11Resource *)show.field, 0, NULL, o->field, FIELD_W * 8, 0);
    OpeningLook look = opening_look(o, show.scale * show.sharp, show.gone);
    memcpy(numbers.u, look.v, sizeof numbers.u);
    numbers.size[0] = o->paper_w, numbers.size[1] = o->paper_h, numbers.size[2] = 0;
    // What is behind gets out of focus as it gets darker, or lighter.
    numbers.size[3] = show.seen[2] ? clampf(look.v[1][2] / 0.65f, 0, 1) * look.v[1][3] : 0;
    numbers.view[0] = (float)show.w * show.sharp, numbers.view[1] = (float)show.h * show.sharp;
    ID3D11DeviceContext_UpdateSubresource(show.to, (ID3D11Resource *)show.numbers, 0, NULL, &numbers, 0, 0);
    const D3D11_VIEWPORT all = { 0, 0, ceilf(numbers.view[0]), ceilf(numbers.view[1]), 0, 1 };
    ID3D11DeviceContext_OMSetRenderTargets(show.to, 1, &show.screen, NULL);
    ID3D11DeviceContext_RSSetViewports(show.to, 1, &all);
    ID3D11DeviceContext_IASetPrimitiveTopology(show.to, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(show.to, show.corners, NULL, 0);
    ID3D11DeviceContext_PSSetShader(show.to, show.paint, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(show.to, 0, 1, &show.numbers);
    ID3D11DeviceContext_PSSetShaderResources(show.to, 0, 3, show.seen);
    ID3D11DeviceContext_PSSetSamplers(show.to, 0, 1, &show.smooth);
    ID3D11DeviceContext_Draw(show.to, 3, 0);
    return SUCCEEDED(IDXGISwapChain1_Present(show.chain, 1, 0));
}

static void end(void) {
    HWND window = show.window;
    show.window = NULL;
    DROP(show.visual); DROP(show.target); DROP(show.composed);
    DROP(show.screen); DROP(show.corners); DROP(show.paint); DROP(show.numbers); DROP(show.smooth); DROP(show.field);
    for (int i = 0; i < 3; i++) DROP(show.seen[i]);
    DROP(show.chain);
    if (show.to) ID3D11DeviceContext_ClearState(show.to), ID3D11DeviceContext_Flush(show.to);
    DROP(show.to); DROP(show.device);
    opening_free(show.o);
    memset(&show, 0, sizeof show);
    if (window) DestroyWindow(window);
    bc_palette_level();
}

static float since_last(void) {
    LARGE_INTEGER now, second;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&second);
    float s = show.last.QuadPart ? (float)(now.QuadPart - show.last.QuadPart) / (float)second.QuadPart : 0;
    show.last = now;
    return s;
}

// --- The window

static LRESULT CALLBACK stage(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_KEYDOWN: case WM_SYSKEYDOWN:
            // What is held or pressed with others is not meant for it: a picture of the screen, or another window.
            if (wp == VK_SHIFT || wp == VK_CONTROL || wp == VK_MENU || wp == VK_LWIN || wp == VK_RWIN || wp == VK_SNAPSHOT || lp & 0x40000000) break;
            [[fallthrough]];
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
            if (show.news < 2) show.news = 2;
            return 0;
        case WM_CLOSE: case WM_DISPLAYCHANGE: case WM_ENDSESSION:
            show.news = 3;
            return 0;
        case WM_SETCURSOR:
            SetCursor(show.leaving ? LoadCursorW(NULL, IDC_ARROW) : NULL);
            return TRUE;
        case WM_MOUSEACTIVATE:
            if (show.leaving) return MA_NOACTIVATEANDEAT;
            break;
        case WM_TIMER:
            if (!show.leaving || window != show.window) return 0;
            // The first pictures of the search may take longer than all of this.
            show.leaves += fminf(since_last(), 0.04f);
            show.gone = ease(0, 1, show.leaves / 0.6f);
            if (show.gone >= 1 || show.news == 3 || !draw()) end();
            return 0;
        default: break;
    }
    return DefWindowProcW(window, msg, wp, lp);
}

// Plays it up to when the search takes over, which is `right` and `down` from its middle. `text` is what opening.blood wrote.
// Returns 0 when it can't, 1 when it was seen, and 2 when it was cut short.
uint64_t bloodcast_opening(uint64_t light, float right, float down, const uint8_t *text, size_t len) {
    HWND palette = bc_palette();
    RECT of;
    MONITORINFO on = { .cbSize = sizeof on };
    if (show.window || !palette || !GetWindowRect(palette, &of) || !GetMonitorInfoW(MonitorFromWindow(palette, MONITOR_DEFAULTTONEAREST), &on)) return 0;
    show.w = on.rcMonitor.right - on.rcMonitor.left, show.h = on.rcMonitor.bottom - on.rcMonitor.top;
    show.scale = bc_scale_of(palette);
    const float w = (float)show.w / show.scale, h = (float)show.h / show.scale;
    if (w < 300 || h < 300) return memset(&show, 0, sizeof show), 0;
    show.o = opening_new(text, len, light, w, h, (float)(of.left + of.right) / 2 / show.scale - (float)on.rcMonitor.left / show.scale - right,
        (float)(of.top + of.bottom) / 2 / show.scale - (float)on.rcMonitor.top / show.scale - down, right, down);
    if (!show.o) return memset(&show, 0, sizeof show), 0;
    const WNDCLASSEXW kind = { .cbSize = sizeof kind, .lpfnWndProc = stage, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"BloodcastOpening" };
    RegisterClassExW(&kind);
    show.window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP, kind.lpszClassName, L"", WS_POPUP, on.rcMonitor.left, on.rcMonitor.top, show.w, show.h, NULL, NULL, kind.hInstance, NULL);
    if (!show.window || !begin(on.rcMonitor.left, on.rcMonitor.top) || !draw()) return end(), 0;
    ShowWindow(show.window, SW_SHOW);
    SetForegroundWindow(show.window);
    uint64_t result = 1;
    const ULONGLONG until = GetTickCount64() + 90000;
    while (!opening_done(show.o) && GetTickCount64() < until) {
        const ULONGLONG from = GetTickCount64();
        opening_go(show.o, since_last());
        if (!draw()) { result = 0; break; }
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) { show.news = 3; PostQuitMessage((int)m.wParam); break; }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        const int news = show.news;
        show.news = 0;
        if (news > 2 || (news == 2 && !opening_cut(show.o))) { result = 2; break; }
        // Nothing waits for a display that is off.
        if (GetTickCount64() - from < 4) Sleep(8);
    }
    if (!result) end();
    return result;
}

// The search is there now, in front of it.
void bloodcast_opening_leaves(void) {
    if (!show.window) return;
    show.leaving = true;
    show.news = 0;
    bc_palette_level();
    HWND palette = bc_palette();
    if (palette) SetWindowPos(show.window, palette, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    since_last();
    SetTimer(show.window, 1, USER_TIMER_MINIMUM, NULL);
}
