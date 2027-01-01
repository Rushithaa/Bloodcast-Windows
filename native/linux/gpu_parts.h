// What the files that draw share: gpu.c, and beside it the letters and the glass.
#pragma once
#include "gpu.h"
#include "behind.h"
#include "gl.h"
#include "glass.h"
#include "host.h"
#include "text.h"

typedef struct { float x0, y0, x1, y1; } Box;

// --- What all windows share

typedef enum { P_QUAD, P_TRIANGLE, P_IMAGE, P_STROKE, P_GLYPH, P_GLASS_SHADOW, P_GLASS, P_GLASS_PLAIN, P_SMALLER, P_SOFTER, P_LAYER, P_WINDOW, P_FLOW, PROGRAMS } Pass;

#define UNIFORMS(X) X(view) X(clips) X(image) X(atlas) X(pictures) X(cast) X(to) X(from) X(part) X(blur) X(optics) X(sharp) X(soft) X(at) X(panel) X(behind) X(shade) X(edge) X(near) X(far) X(wide) X(run) X(pieces)
typedef struct {
    GLuint id;
    bool   tried;
#define FIELD(name) GLint name;
    UNIFORMS(FIELD)
#undef FIELD
} Program;

typedef struct {
    float    box[4];   // points
    float    place[4]; // pixels
    uint16_t cell[4];  // texels
    H4       ink;
    uint32_t info[2];
} GlyphInst;
_Static_assert(sizeof(GlyphInst) == 56, "GlyphInst");

typedef struct {
    uint64_t key; // 0 is free
    uint32_t gid;
    uint16_t x, y, w, h;
    int16_t  left, top;
    bool     color;
} Glyph;

#define PIECES 8 // as in shaders.glsl.inc

// Glass that runs together: from where to where in points, from left to right, and how far each flows into the last one.
typedef struct {
    int   count;
    float x, w;
    float each[PIECES][4];
} Run;

typedef struct {
    GLuint   tex;
    uint32_t size, x, y, row; // where the next one goes, and how high its row is
} Atlas;

#define GLYPHS 4096u // slots, a power of two

typedef struct {
    Gl      *gl;
    uint32_t windows;
    float    mixes;  // see `u_view`
    Program  programs[PROGRAMS];
    GLuint   vao, stream, clips;
    uint32_t clip_rows;
    Atlas    letters, pictures;
    uint32_t glyph_count;
    Glyph    glyphs[GLYPHS];
} Shared;

typedef struct { GLuint tex, fbo; int w, h; } Picture;
#define SOFT_LEVELS 4
typedef struct { Picture level[SOFT_LEVELS], turn; } Softened; // level n is 2^n times smaller; 0 stays empty

typedef struct { uint32_t id, w, h; GLuint tex; } Image;

struct BloodcastGpu {
    Shared          *s;
    BloodcastSurface on;
    BloodcastLook    look;
    EGLSurface       surface;
    void            *wl_window;
    Behind          *behind;
    GLuint           desktop;           // what lies behind the window
    int              desktop_w, desktop_h;
    Picture          scene, under, layer, grab, shot;
    bool             in_layer;          // something was drawn on `layer` that `scene` lacks
    Softened         soft;
    Picture          around;            // the panel and the desktop beside it, small
    Softened         near;              // the same, blurred
    int              near_level;        // 0 without it
    Softened         pane;              // what is behind the window, as long as its glass swings
    int              pane_level;
    float            swung;             // how far it had swung on `under`
    struct {
        bool          on;
        BloodcastFlow at;
        BloodcastLook looks[2]; // its own, and that of the other window
        Softened      soft[2];
        int           level[2]; // what is behind, blurred as each of them has it. Below 0 when that is not made yet
        Picture       pane[2];
    } flow;
    struct {
        Picture  was;      // its last frame in the look before this one, as long as that fades out
        bool     light;
        uint64_t began;    // when the first frame of the new look came, or 0 before
    } turn;
    bool             under_stale, drew;
    bool             hurries; // it was told not to wait for the screen
    Image           *images;
    uint32_t         image_count, image_cap;
};

// Without a graphics card Mesa takes up to a third of a second for a program of ours, and makes another of its own for each
// place within the first 2 KB that a draw reads from, and for each unit with no picture. So nothing lies there, and every
// unit that a program reads has a picture, needed or not.
#define LEAD 2048

static inline Box grown(Box b, float by) { return (Box){b.x0 - by, b.y0 - by, b.x1 + by, b.y1 + by}; }
static inline Box quad_box(const QuadInst *q, float scale) { return (Box){q->rect.x * scale, q->rect.y * scale, (q->rect.x + q->rect.z) * scale, (q->rect.y + q->rect.w) * scale}; }

// --- Programs and pictures (gpu.c)

const Program *bloodcast_gpu_use(Shared *s, Pass pass, float w, float h, float scale);
void bloodcast_gpu_bind(int unit, GLuint tex);
GLuint bloodcast_gpu_texture(GLint filter);
bool bloodcast_gpu_picture(Picture *p, int w, int h, GLint format);
void bloodcast_gpu_drop_soft(Softened *s);
void bloodcast_gpu_draw_into(const Picture *p);
void bloodcast_gpu_copy(const Picture *from, const Picture *to, Box b);
void bloodcast_gpu_fill(const Program *p, Box b);
int bloodcast_gpu_soften(Shared *s, Softened *soft, GLuint from, int w, int h, const Box *boxes, int n, float sigma, float *reach);
void bloodcast_gpu_draw(Pass layout, size_t at, uint32_t count);
void bloodcast_gpu_lay_down(BloodcastGpu *g, bool fades);

// --- Letters (gpu_letters.c)

typedef struct { uint8_t *bytes; size_t len, cap; } Bytes;

// One run of text on its way to glyphs.
typedef struct {
    Shared   *s;
    Bytes    *out;
    GlyphInst base;
    float     shift_x, shift_y, loose, zoom_x, zoom_y;
    bool      heavy, full;
} Pen;

void *bloodcast_gpu_more(Bytes *b, size_t size);
float bloodcast_gpu_linear(uint8_t c);
void bloodcast_gpu_forget_letters(Shared *s);
void bloodcast_gpu_put_letters(Pen *p, const TextRun *r, const BloodcastFrame *f, float scale);

// --- Glass (gpu_glass.c)

#define TOGETHER 16

bool bloodcast_gpu_level_with(const QuadInst *a, const QuadInst *b);
Run bloodcast_gpu_run_of(const QuadInst *q, uint32_t count);
void bloodcast_gpu_draw_glass(BloodcastGpu *g, const QuadInst *q, size_t at, uint32_t count, GlassKind kind, const Run *run);
int bloodcast_gpu_soften_behind(BloodcastGpu *g, const BloodcastLook *l, Box rect, Softened *soft);
void bloodcast_gpu_draw_pane(BloodcastGpu *g, const BloodcastLook *l, const Picture *to, float aside, Box rect, float r, const Softened *soft, int level);
void bloodcast_gpu_drop_pane(BloodcastGpu *g);
void bloodcast_gpu_draw_under(BloodcastGpu *g);
