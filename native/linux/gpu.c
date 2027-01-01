#include "gpu_parts.h"
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *const PASS_NAMES[PROGRAMS] = {"QUAD", "TRIANGLE", "IMAGE", "STROKE", "GLYPH", "GLASS_SHADOW", "GLASS", "GLASS_PLAIN", "SMALLER", "SOFTER", "LAYER", "WINDOW", "FLOW"};

#define LANES 9
typedef struct { GLint size; GLenum type; int16_t offset; } Lane;
typedef struct { uint32_t stride; Lane lanes[LANES]; } Layout;
static const Layout LAYOUTS[] = {
    [P_QUAD] = {sizeof(QuadInst), {{4, GL_FLOAT, 0}, {4, GL_FLOAT, 16}, {2, GL_UNSIGNED_INT, 32}, {4, GL_HALF_FLOAT, 40}, {4, GL_HALF_FLOAT, 48}, {4, GL_HALF_FLOAT, 56}, {4, GL_HALF_FLOAT, 64}, {4, GL_HALF_FLOAT, 72}}},
    [P_TRIANGLE] = {sizeof(TriInst), {{4, GL_FLOAT, 0}, {2, GL_FLOAT, 16}, {4, GL_HALF_FLOAT, 24}, {4, GL_HALF_FLOAT, 32}, {4, GL_HALF_FLOAT, 40}, {4, GL_UNSIGNED_INT, 48}}},
    [P_IMAGE] = {sizeof(ImageInst), {{4, GL_FLOAT, 0}, {4, GL_FLOAT, 16}, {4, GL_FLOAT, 32}, {4, GL_HALF_FLOAT, 48}, {2, GL_UNSIGNED_INT, 56}}},
    // With the stroke before it: its ends, its ink and what it is.
    [P_STROKE] = {sizeof(StrokeInst), {{4, GL_FLOAT, 0}, {4, GL_FLOAT, 16}, {4, GL_HALF_FLOAT, 32}, {4, GL_HALF_FLOAT, 40}, {4, GL_UNSIGNED_INT, 48}, {4, GL_FLOAT, -64}, {4, GL_FLOAT, -48}, {4, GL_HALF_FLOAT, -24}, {4, GL_UNSIGNED_INT, -16}}},
    [P_GLYPH] = {sizeof(GlyphInst), {{4, GL_FLOAT, 0}, {4, GL_FLOAT, 16}, {4, GL_UNSIGNED_SHORT, 32}, {4, GL_HALF_FLOAT, 40}, {2, GL_UNSIGNED_INT, 48}}},
};

static Shared *g_shared[3];

static int pixels(float pt, float scale) { return (int)lroundf(pt * scale); }
static int frame_w(const BloodcastGpu *g) { return pixels(g->on.w_pt, g->on.scale); }
static int frame_h(const BloodcastGpu *g) { return pixels(g->on.h_pt, g->on.scale); }
static int margin(const BloodcastGpu *g) { return pixels(g->on.margin_pt, g->on.scale); }

// --- Programs and pictures

const Program *bloodcast_gpu_use(Shared *s, Pass pass, float w, float h, float scale) {
    Program *p = &s->programs[pass];
    if (!p->tried) {
        p->tried = true;
        if (!(p->id = bloodcast_gl_program(PASS_NAMES[pass]))) return NULL;
        p_glUseProgram(p->id);
#define FIND(name) p->name = p_glGetUniformLocation(p->id, "u_" #name);
        UNIFORMS(FIND)
#undef FIND
        // Unit 0 is what a pass reads, 1 the clips, 2 and 3 the letters, 4 a second picture.
        p_glUniform1i(p->image, 0); p_glUniform1i(p->from, 0); p_glUniform1i(p->sharp, 0);
        p_glUniform1i(p->clips, 1); p_glUniform1i(p->atlas, 2); p_glUniform1i(p->pictures, 3);
        p_glUniform1i(p->soft, 4); p_glUniform1i(p->behind, 4); p_glUniform1i(p->near, 5); p_glUniform1i(p->far, 6);
    }
    if (!p->id) return NULL;
    p_glUseProgram(p->id);
    p_glUniform4f(p->view, w, h, scale, s->mixes);
    return p;
}

void bloodcast_gpu_bind(int unit, GLuint tex) {
    p_glActiveTexture(GL_TEXTURE0 + (GLenum)unit);
    p_glBindTexture(GL_TEXTURE_2D, tex);
}

GLuint bloodcast_gpu_texture(GLint filter) {
    GLuint t;
    p_glGenTextures(1, &t);
    bloodcast_gpu_bind(0, t);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter == GL_NEAREST ? GL_NEAREST : GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

static void drop(Picture *p) {
    if (p->fbo) p_glDeleteFramebuffers(1, &p->fbo);
    if (p->tex) p_glDeleteTextures(1, &p->tex);
    *p = (Picture){0};
}

void bloodcast_gpu_drop_soft(Softened *s) {
    for (int i = 0; i < SOFT_LEVELS; i++) drop(&s->level[i]);
    drop(&s->turn);
}

// Blending happens in linear light, as the picture is sRGB.
bool bloodcast_gpu_picture(Picture *p, int w, int h, GLint format) {
    if (p->fbo && p->w == w && p->h == h) return true;
    drop(p);
    if (w < 1 || h < 1) return false;
    p->tex = bloodcast_gpu_texture(GL_LINEAR);
    p_glTexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, format == GL_BGRA_EXT ? GL_BGRA_EXT : GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    p_glGenFramebuffers(1, &p->fbo);
    p_glBindFramebuffer(GL_FRAMEBUFFER, p->fbo);
    p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, p->tex, 0);
    p->w = w;
    p->h = h;
    if (p_glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) return true;
    drop(p);
    return false;
}

void bloodcast_gpu_draw_into(const Picture *p) {
    p_glBindFramebuffer(GL_FRAMEBUFFER, p->fbo);
    p_glViewport(0, 0, p->w, p->h);
}

void bloodcast_gpu_copy(const Picture *from, const Picture *to, Box b) {
    int x0 = (int)fmaxf(floorf(b.x0), 0.0f), y0 = (int)fmaxf(floorf(b.y0), 0.0f), x1 = (int)fminf(ceilf(b.x1), (float)from->w), y1 = (int)fminf(ceilf(b.y1), (float)from->h);
    if (x1 <= x0 || y1 <= y0) return;
    p_glBindFramebuffer(GL_READ_FRAMEBUFFER, from->fbo);
    p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, to->fbo);
    p_glBlitFramebuffer(x0, y0, x1, y1, x0, y0, x1, y1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
}

void bloodcast_gpu_fill(const Program *p, Box b) {
    p_glUniform4f(p->to, b.x0, b.y0, b.x1 - b.x0, b.y1 - b.y0);
    p_glDrawArrays(GL_TRIANGLES, 0, 6);
}

static Box scaled(Box b, float k, const Picture *in) {
    return (Box){fmaxf(floorf(b.x0 * k), 0.0f), fmaxf(floorf(b.y0 * k), 0.0f), fminf(ceilf(b.x1 * k), (float)in->w), fminf(ceilf(b.y1 * k), (float)in->h)};
}

// A Gaussian blur of `sigma` pixels in each of `boxes`, in pixels of `from`. Returns the level it is in: wide ones are
// made on a smaller picture, and drawing them smoothly out of it again adds what the first steps left out.
int bloodcast_gpu_soften(Shared *s, Softened *soft, GLuint from, int w, int h, const Box *boxes, int n, float sigma, float *reach) {
    int level = 0;
    while (level < SOFT_LEVELS - 1 && sigma / (float)(1 << level) > 2.8f) level++;
    if (level == 0) level = 1;
    float left = sigma * sigma;
    for (int i = 0; i < level; i++) left -= 0.75f * (float)(1 << (2 * i));
    float one = (float)(1 << level);
    left = left / (one * one) - 1.0f / 3.0f;
    float width = sqrtf(fmaxf(left, 0.09f));
    *reach = 3.0f * width * one + 4.0f * one;
    p_glDisable(GL_BLEND);
    GLuint tex = from;
    int tw = w, th = h;
    for (int i = 1; i <= level; i++) {
        Picture *to = &soft->level[i];
        if (!bloodcast_gpu_picture(to, (tw + 1) / 2, (th + 1) / 2, GL_RGBA8)) return 0;
        const Program *p = bloodcast_gpu_use(s, P_SMALLER, (float)to->w, (float)to->h, 1.0f);
        if (!p) return 0;
        bloodcast_gpu_draw_into(to);
        bloodcast_gpu_bind(0, tex);
        p_glUniform4f(p->part, (float)tw, (float)th, (float)tw, (float)th);
        p_glUniform4f(p->at, 0.0f, 0.0f, 2.0f, 2.0f);
        for (int k = 0; k < n; k++) bloodcast_gpu_fill(p, scaled(grown(boxes[k], *reach), 1.0f / (float)(1 << i), to));
        tex = to->tex;
        tw = to->w;
        th = to->h;
    }
    Picture *last = &soft->level[level];
    if (!bloodcast_gpu_picture(&soft->turn, last->w, last->h, GL_RGBA8)) return 0;
    const Program *p = bloodcast_gpu_use(s, P_SOFTER, (float)last->w, (float)last->h, 1.0f);
    if (!p) return 0;
    p_glUniform4f(p->part, (float)last->w, (float)last->h, (float)last->w, (float)last->h);
    for (int turn = 0; turn < 2; turn++) {
        bloodcast_gpu_draw_into(turn ? last : &soft->turn);
        bloodcast_gpu_bind(0, turn ? soft->turn.tex : last->tex);
        p_glUniform4f(p->blur, turn ? 0.0f : 1.0f, turn ? 1.0f : 0.0f, width, 0.0f);
        for (int k = 0; k < n; k++) {
            Box b = grown(boxes[k], 3.0f * one);
            if (!turn) { b.y0 -= 3.0f * width * one; b.y1 += 3.0f * width * one; }
            bloodcast_gpu_fill(p, scaled(b, 1.0f / one, last));
        }
    }
    return level;
}

// --- Letters
// --- A frame's parts in the order they are drawn: by layer, by band, then quads, triangles, images, strokes, letters

#define KEYS 512u // the base layer's 256 bands, then the overlay's

typedef struct { size_t at; uint32_t first[KEYS + 1]; } Sorted;

static uint32_t key_of(uint32_t flags) { return (flags & FLAG_OVERLAY ? 256u : 0u) | FLAG_BAND(flags); }
static uint32_t quad_key(const void *p) { return key_of(((const QuadInst *)p)->flags); }
static uint32_t tri_key(const void *p) { return key_of(((const TriInst *)p)->meta.y); }
static uint32_t image_key(const void *p) { return key_of(((const ImageInst *)p)->flags); }
static uint32_t stroke_key(const void *p) { return key_of(((const StrokeInst *)p)->meta.z); }
static uint32_t run_key(const void *p) {
    const TextRun *r = p;
    uint32_t lanes[4];
    memcpy(lanes, &r->clip, sizeof lanes);
    return (r->align & RUN_OVERLAY ? 256u : 0u) | ((r->align & (RUN_BANDED | RUN_CLIP_INDEX)) == (RUN_BANDED | RUN_CLIP_INDEX) ? lanes[1] & 255u : 0u);
}

static bool sort(Bytes *out, Sorted *to, const void *items, uint64_t count, size_t size, uint32_t (*key)(const void *)) {
    memset(to->first, 0, sizeof to->first);
    out->len = (out->len + 15) & ~(size_t)15;
    to->at = out->len;
    if (!count) return true;
    uint8_t *room = bloodcast_gpu_more(out, count * size);
    if (!room) return false;
    const uint8_t *from = items;
    for (uint64_t i = 0; i < count; i++) to->first[key(from + i * size) + 1]++;
    for (uint32_t k = 0; k < KEYS; k++) to->first[k + 1] += to->first[k];
    uint32_t next[KEYS];
    memcpy(next, to->first, sizeof next);
    for (uint64_t i = 0; i < count; i++) memcpy(room + next[key(from + i * size)]++ * size, from + i * size, size);
    return true;
}

// Blood marks the control that has the keyboard with a thin line, 3.5 points outside of it. As in Settings on a Mac it is
// a quiet outline here, a little closer, and a field of glass gets a soft edge of its own shape instead.
static void quiet_rings(const BloodcastGpu *g, QuadInst *quads, uint64_t count) {
    const bool more = g->look.more_contrast;
    const _Float16 ink = g->look.light ? 0.0f : 1.0f;
    for (uint64_t i = 0; i < count; i++) {
        QuadInst *q = quads + i;
        if (q->kind != QUAD_RECT || q->border.x != 1.5f || q->fill.w != 0.0f || fabsf((float)q->second_ink.w - 0.8f) > 0.01f) continue;
        QuadInst *field = NULL;
        for (uint64_t k = 0; k < count && !field; k++) {
            QuadInst *f = quads + k;
            if (f->kind == QUAD_GLASS_PILL && fabsf(f->rect.x - q->rect.x - 3.5f) < 0.3f && fabsf(f->rect.y - q->rect.y - 3.5f) < 0.3f && fabsf(q->rect.z - f->rect.z - 7.0f) < 0.6f) field = f;
        }
        const _Float16 a = more ? 1.0f : field ? 0.25f : 0.495f, in = field && !more && !g->look.light ? 0.065f : 0.0f;
        q->border.x = field && !more ? 1.0f : 2.0f;
        if (field) { q->rect = field->rect; q->radii = field->radii; }
        else { q->rect.x += 0.5f; q->rect.y += 0.5f; q->rect.z -= 1.0f; q->rect.w -= 1.0f; }
        q->second_ink = (typeof(q->second_ink)){ink * a, ink * a, ink * a, a};
        q->fill = (typeof(q->fill)){in, in, in, in};
        if (field > q && quad_key(field) == quad_key(q)) { // on the glass, not under it
            const QuadInst ring = *q;
            memmove(q, q + 1, (size_t)(field - q) * sizeof *q);
            *field = ring;
        }
    }
}

void bloodcast_gpu_draw(Pass layout, size_t at, uint32_t count) {
    const Layout *l = &LAYOUTS[layout];
    if (!count) return;
    for (GLuint i = 0; i < LANES; i++) {
        const Lane *n = &l->lanes[i];
        if (!n->size) { p_glEnableVertexAttribArray(i); p_glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, (GLsizei)l->stride, (void *)at); p_glVertexAttribDivisor(i, 1); continue; }
        p_glEnableVertexAttribArray(i);
        if (n->type == GL_UNSIGNED_INT) p_glVertexAttribIPointer(i, n->size, n->type, (GLsizei)l->stride, (void *)(at + n->offset));
        else p_glVertexAttribPointer(i, n->size, n->type, GL_FALSE, (GLsizei)l->stride, (void *)(at + n->offset));
        p_glVertexAttribDivisor(i, 1);
    }
    p_glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei)count);
}

static bool touch(Box a, Box b) { return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1; }

// What was drawn of a layer goes on the rest, and the next one begins.
void bloodcast_gpu_lay_down(BloodcastGpu *g, bool fades) {
    if (!g->in_layer) return;
    g->in_layer = false;
    const Program *p = bloodcast_gpu_use(g->s, P_LAYER, (float)g->scene.w, (float)g->scene.h, g->on.scale);
    bloodcast_gpu_draw_into(&g->scene);
    if (!p) return;
    bloodcast_gpu_bind(0, g->layer.tex);
    const typeof(g->look.fade) *f = &g->look.fade;
    p_glUniform4f(p->part, f->head, f->top, f->gone, fades ? f->whole : 0.0f);
    p_glUniform4f(p->edge, f->wide, f->margin, fmaxf(g->look.panel_radius, 0.0f), 0.0f);
    bloodcast_gpu_fill(p, (Box){0.0f, 0.0f, (float)g->scene.w, (float)g->scene.h});
}

static void in_layer(BloodcastGpu *g) {
    if (g->in_layer) return;
    g->in_layer = true;
    bloodcast_gpu_draw_into(&g->layer);
    p_glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    p_glClear(GL_COLOR_BUFFER_BIT);
}

static void draw_quads(BloodcastGpu *g, const QuadInst *q, size_t at, uint32_t count) {
    float w = g->on.w_pt, h = g->on.h_pt, scale = g->on.scale;
    for (uint32_t i = 0; i < count;) {
        uint32_t n = i;
        if (q[i].kind != QUAD_GLASS && q[i].kind != QUAD_GLASS_PILL) {
            while (n < count && q[n].kind != QUAD_GLASS && q[n].kind != QUAD_GLASS_PILL) n++;
            in_layer(g);
            if (bloodcast_gpu_use(g->s, P_QUAD, w, h, scale)) bloodcast_gpu_draw(P_QUAD, at + i * sizeof *q, n - i);
        } else {
            float kind = q[i].border.y;
            if (kind == GLASS_FLUID) {
                while (++n < count && n - i < PIECES && (float)q[n].border.y == GLASS_FLUID && bloodcast_gpu_level_with(&q[i], &q[n])) {}
                const Run run = bloodcast_gpu_run_of(&q[i], n - i);
                bloodcast_gpu_draw_glass(g, &q[i], at + i * sizeof *q, n - i, GLASS_REGULAR, &run);
                i = n;
                continue;
            }
            for (n = i + 1; n < count && n - i < TOGETHER && (q[n].kind == QUAD_GLASS || q[n].kind == QUAD_GLASS_PILL) && (float)q[n].border.y == kind; n++) {
                bool apart = true;
                for (uint32_t k = i; k < n && apart; k++) apart = !touch(quad_box(&q[k], scale), quad_box(&q[n], scale));
                if (!apart) break;
            }
            bloodcast_gpu_draw_glass(g, &q[i], at + i * sizeof *q, n - i, kind >= 0.0f && kind < GLASS_KINDS ? (GlassKind)kind : GLASS_REGULAR, NULL);
        }
        i = n;
    }
}

static const Image *find_image(const BloodcastGpu *g, uint32_t id) {
    for (uint32_t i = 0; i < g->image_count; i++) if (g->images[i].id == id) return &g->images[i];
    return NULL;
}

static void draw_images(BloodcastGpu *g, const ImageInst *all, size_t at, uint32_t count) {
    for (uint32_t i = 0, n; i < count; i = n) {
        for (n = i + 1; n < count && all[n].image == all[i].image; n++) {}
        const Image *image = find_image(g, all[i].image);
        if (!image || !bloodcast_gpu_use(g->s, P_IMAGE, g->on.w_pt, g->on.h_pt, g->on.scale)) continue;
        bloodcast_gpu_bind(0, image->tex);
        bloodcast_gpu_draw(P_IMAGE, at + i * sizeof *all, n - i);
    }
}

// --- Frames

static bool upload_clips(Shared *s, const BloodcastFrame *f) {
    uint32_t rows = (uint32_t)((f->clip_count + 255) / 256);
    if (!s->clips) s->clips = bloodcast_gpu_texture(GL_NEAREST);
    bloodcast_gpu_bind(1, s->clips);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    if (rows > s->clip_rows || !s->clip_rows) {
        uint32_t want = rows > 4 ? rows * 2 : 4;
        p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 512, (GLsizei)want, 0, GL_RGBA, GL_FLOAT, NULL);
        s->clip_rows = want;
    }
    uint32_t whole = (uint32_t)(f->clip_count / 256), rest = (uint32_t)(f->clip_count % 256);
    if (whole) p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 512, (GLsizei)whole, GL_RGBA, GL_FLOAT, f->clips);
    if (rest) p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, (GLint)whole, (GLsizei)rest * 2, 1, GL_RGBA, GL_FLOAT, f->clips + whole * 256);
    return true;
}

static bool draw_scene(BloodcastGpu *g, const BloodcastFrame *f) {
    static Bytes stream, letters;
    static Sorted quads, tris, images, strokes, runs;
    static uint32_t glyph_first[KEYS + 1];
    Shared *s = g->s;
    s->mixes = g->look.fades ? bloodcast_from_right() ? 3.0f : 2.0f : g->look.settings ? 1.0f : 0.0f;
    if (!bloodcast_gpu_picture(&g->scene, frame_w(g), frame_h(g), GL_RGBA8) || !bloodcast_gpu_picture(&g->layer, frame_w(g), frame_h(g), g->look.settings ? GL_RGBA8 : GL_SRGB8_ALPHA8)) return false;
    p_glBindVertexArray(s->vao);
    p_glBindBuffer(GL_ARRAY_BUFFER, s->stream);
    upload_clips(s, f);
    bloodcast_gpu_draw_under(g);

    stream.len = 0;
    if (!sort(&stream, &runs, f->runs, f->run_count, sizeof *f->runs, run_key)) return false;
    for (int again = 0; again < 4; again++) {
        // macOS draws light words on dark with wider strokes, in windows. The palette has its own way with them there.
        Pen pen = {.s = s, .out = &letters, .heavy = g->on.roams && !g->look.light};
        letters.len = 0;
        for (uint32_t k = 0, i = 0; k < KEYS; k++) {
            glyph_first[k] = (uint32_t)(letters.len / sizeof(GlyphInst));
            for (; i < runs.first[k + 1] && !pen.full; i++) bloodcast_gpu_put_letters(&pen, (const TextRun *)(stream.bytes + runs.at) + i, f, g->on.scale);
        }
        glyph_first[KEYS] = (uint32_t)(letters.len / sizeof(GlyphInst));
        if (!pen.full) break;
        if (s->glyph_count) bloodcast_gpu_forget_letters(s); // the table is full, not the atlas
    }
    stream.len = 0;
    void *lead = bloodcast_gpu_more(&stream, LEAD);
    if (!lead) return false;
    memset(lead, 0, LEAD);
    if (!sort(&stream, &quads, f->quads, f->quad_count, sizeof *f->quads, quad_key) || !sort(&stream, &tris, f->tris, f->tri_count, sizeof *f->tris, tri_key)
        || !sort(&stream, &images, f->images, f->image_count, sizeof *f->images, image_key) || !(lead = bloodcast_gpu_more(&stream, sizeof(StrokeInst))) || !memset(lead, 0, sizeof(StrokeInst)) || !sort(&stream, &strokes, f->strokes, f->stroke_count, sizeof *f->strokes, stroke_key)) return false;
    quiet_rings(g, (QuadInst *)(stream.bytes + quads.at), f->quad_count);
    size_t letters_at = stream.len = (stream.len + 15) & ~(size_t)15;
    if (letters.len) {
        void *to = bloodcast_gpu_more(&stream, letters.len);
        if (!to) return false;
        memcpy(to, letters.bytes, letters.len);
    }
    p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)stream.len, stream.bytes, GL_STREAM_DRAW);

    bloodcast_gpu_copy(&g->under, &g->scene, (Box){0.0f, 0.0f, (float)g->scene.w, (float)g->scene.h});
    bloodcast_gpu_draw_into(&g->scene);
    p_glEnable(GL_BLEND);
    p_glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    if (s->letters.tex) bloodcast_gpu_bind(2, s->letters.tex);
    if (s->pictures.tex) bloodcast_gpu_bind(3, s->pictures.tex);
    float w = g->on.w_pt, h = g->on.h_pt, scale = g->on.scale;
    for (uint32_t k = 0; k < KEYS; k++) {
        if (k == KEYS / 2) bloodcast_gpu_lay_down(g, true);
        uint32_t n = quads.first[k + 1] - quads.first[k], from = quads.first[k];
        if (n) draw_quads(g, (const QuadInst *)(stream.bytes + quads.at) + from, quads.at + from * sizeof(QuadInst), n);
        if (tris.first[k + 1] + images.first[k + 1] + strokes.first[k + 1] + glyph_first[k + 1] > tris.first[k] + images.first[k] + strokes.first[k] + glyph_first[k]) in_layer(g);
        n = tris.first[k + 1] - tris.first[k];
        if (n && bloodcast_gpu_use(s, P_TRIANGLE, w, h, scale)) bloodcast_gpu_draw(P_TRIANGLE, tris.at + tris.first[k] * sizeof(TriInst), n);
        n = images.first[k + 1] - (from = images.first[k]);
        if (n) draw_images(g, (const ImageInst *)(stream.bytes + images.at) + from, images.at + from * sizeof(ImageInst), n);
        n = strokes.first[k + 1] - strokes.first[k];
        if (n && bloodcast_gpu_use(s, P_STROKE, w, h, scale)) bloodcast_gpu_draw(P_STROKE, strokes.at + strokes.first[k] * sizeof(StrokeInst), n);
        n = glyph_first[k + 1] - glyph_first[k];
        if (n && bloodcast_gpu_use(s, P_GLYPH, w, h, scale)) bloodcast_gpu_draw(P_GLYPH, letters_at + glyph_first[k] * sizeof(GlyphInst), n);
    }
    bloodcast_gpu_lay_down(g, false);
    p_glDisable(GL_BLEND);
    return true;
}

// The shadow of a window: its blur and strength, the dark line around, and how far down it lies.
static void shade_of(const BloodcastLook *l, float out[4]) {
    const float search[] = {15.0f, l->light ? 0.25f : 0.303f, l->light ? 0.276f : 0.851f, 4.0f}, rests[] = {15.1f, l->light ? 0.218f : 0.45f, search[2], 7.05f};
    const float front[] = {38.6f, l->light ? 0.30f : 0.62f, l->light ? 0.276f : 0.97f, 17.0f};
    memcpy(out, !l->settings ? search : l->rests ? rests : front, sizeof search);
}

// The window while it flows, see `BloodcastFlow`. Draws the glass anew where that is now, and lays on it what the last frame
// has more than its own glass.
static void draw_flow(BloodcastGpu *g, GLuint fbo, int w, int h, bool flip) {
    const BloodcastFlow *f = &g->flow.at;
    const float scale = g->on.scale, aside = (float)margin(g) / scale;
    const Box rect = {f->x, f->y, f->x + f->w, f->y + f->h};
    p_glBindVertexArray(g->s->vao);
    p_glBindBuffer(GL_ARRAY_BUFFER, g->s->stream);
    for (int i = 0; i < 2 && f->seen > 0.0f; i++) {
        if (i ? f->other <= 0.0f : f->other >= 1.0f) continue;
        BloodcastLook *l = &g->flow.looks[i];
        if (!i) *l = g->look;
        l->blurs = g->look.blurs;
        if (g->flow.level[i] < 0) g->flow.level[i] = bloodcast_gpu_soften_behind(g, l, grown((Box){fminf(0.0f, f->x), fminf(0.0f, f->y), fmaxf(g->on.w_pt, f->x + f->w), fmaxf(g->on.h_pt, f->y + f->h)}, 4.0f), &g->flow.soft[i]);
        if (bloodcast_gpu_picture(&g->flow.pane[i], w, h, GL_RGBA8)) bloodcast_gpu_draw_pane(g, l, &g->flow.pane[i], aside, rect, f->radius, &g->flow.soft[i], g->flow.level[i]);
    }
    const Program *p = bloodcast_gpu_use(g->s, P_FLOW, (float)w, (float)h, scale);
    p_glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    p_glViewport(0, 0, w, h);
    if (!p) return;
    p_glDisable(GL_BLEND);
    bloodcast_gpu_bind(0, g->scene.tex);
    bloodcast_gpu_bind(4, g->under.tex);
    bloodcast_gpu_bind(5, g->flow.pane[0].tex);
    bloodcast_gpu_bind(6, g->flow.pane[1].tex);
    float own[4], other[4];
    shade_of(&g->look, own);
    shade_of(&g->flow.looks[1], other);
    for (int i = 0; i < 4; i++) own[i] += (other[i] - own[i]) * f->other;
    own[1] *= f->shade;
    own[2] *= f->shade;
    p_glUniform4fv(p->shade, 1, own);
    p_glUniform4f(p->part, (float)g->scene.w, (float)g->scene.h, (float)margin(g), f->radius);
    p_glUniform4f(p->edge, f->x * scale, f->y * scale, f->w * scale, f->h * scale);
    p_glUniform4f(p->optics, f->side_x * scale, f->side_y * scale, f->page_x * scale, f->page_y * scale);
    p_glUniform4f(p->wide, f->side, f->page, f->split * scale, f->other);
    p_glUniform4f(p->at, 0.0f, 0.0f, f->seen, flip ? 1.0f : 0.0f);
    bloodcast_gpu_fill(p, (Box){0.0f, 0.0f, (float)w, (float)h});
}

// How far the window has gone from its last look to this one. As long as the Mac's own windows take.
#define TURN_NS 280000000.0f
static float turned(const BloodcastGpu *g) {
    if (!g->turn.was.fbo || g->turn.was.w != g->scene.w || g->turn.was.h != g->scene.h) return 1.0f;
    return g->turn.began ? fminf((float)(bloodcast_now_ns() - g->turn.began) / TURN_NS, 1.0f) : 0.0f;
}

// The frame with its round corners and its shadow, as the screen wants it: not linear, and top row last.
static void draw_window(BloodcastGpu *g, GLuint fbo, bool flip) {
    int m = margin(g), w = frame_w(g) + 2 * m, h = frame_h(g) + 2 * m;
    if (g->flow.on) return draw_flow(g, fbo, w, h, flip);
    const Program *p = bloodcast_gpu_use(g->s, P_WINDOW, (float)w, (float)h, g->on.scale);
    p_glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    p_glViewport(0, 0, w, h);
    if (!p) return;
    p_glDisable(GL_BLEND);
    bloodcast_gpu_bind(0, g->scene.tex);
    const BehindPicture *b = g->desktop && !g->on.alpha ? bloodcast_behind_picture(g->behind) : NULL;
    bloodcast_gpu_bind(4, b ? g->desktop : g->scene.tex);
    bloodcast_gpu_bind(5, g->scene.tex);
    float shade[4];
    shade_of(&g->look, shade);
    const float t = turned(g), left = 1.0f - t * t * (3.0f - 2.0f * t);
    if (left > 0.0f) {
        BloodcastLook l = g->look;
        float was[4];
        l.light = g->turn.light;
        shade_of(&l, was);
        for (int i = 0; i < 4; i++) shade[i] += (was[i] - shade[i]) * left;
        bloodcast_gpu_bind(5, g->turn.was.tex);
    }
    p_glUniform4f(p->wide, left, 0.0f, 0.0f, 0.0f);
    p_glUniform4fv(p->shade, 1, shade);
    p_glUniform4f(p->part, (float)g->scene.w, (float)g->scene.h, (float)m, g->look.panel_radius);
    p_glUniform4f(p->at, b ? b->x : 0.0f, b ? b->y : 0.0f, b ? b->scale / g->on.scale : 0.0f, flip ? 1.0f : 0.0f);
    bloodcast_gpu_fill(p, (Box){0.0f, 0.0f, (float)w, (float)h});
}

// Without the window: Mesa takes a buffer for that as soon as it is current, and keeps it when the window gets another
// size or scale before the frame is there.
static bool current(BloodcastGpu *g) {
    Gl *gl = g->s->gl;
    return p_eglMakeCurrent(gl->display, EGL_NO_SURFACE, EGL_NO_SURFACE, gl->context);
}

void bloodcast_gpu_turn(BloodcastGpu *g) {
    if (!g || !g->drew || !g->scene.fbo || !current(g) || !bloodcast_gpu_picture(&g->turn.was, g->scene.w, g->scene.h, GL_RGBA8)) return;
    bloodcast_gpu_copy(&g->scene, &g->turn.was, (Box){0.0f, 0.0f, (float)g->scene.w, (float)g->scene.h});
    g->turn.light = g->look.light;
    g->turn.began = 0;
}

bool bloodcast_gpu_turns(const BloodcastGpu *g) { return g && g->turn.was.fbo; }

static bool onto_window(BloodcastGpu *g) {
    Gl *gl = g->s->gl;
    if (!p_eglMakeCurrent(gl->display, g->surface, g->surface, gl->context)) return false;
    if (!g->hurries) p_eglSwapInterval(gl->display, 0);
    g->hurries = true;
    draw_window(g, 0, true);
    if (g->turn.was.fbo && turned(g) >= 1.0f) drop(&g->turn.was);
    return p_eglSwapBuffers(gl->display, g->surface);
}

uint64_t bloodcast_gpu_present(BloodcastGpu *g, const BloodcastFrame *f) {
    if (!g || !f || !current(g)) return 0;
    struct timespec from, to;
    clock_gettime(CLOCK_MONOTONIC, &from);
    if (!draw_scene(g, f)) return 0;
    g->drew = true;
    if (g->turn.was.fbo && !g->turn.began) g->turn.began = bloodcast_now_ns();
    if (g->surface != EGL_NO_SURFACE && !onto_window(g)) return 0;
    clock_gettime(CLOCK_MONOTONIC, &to);
    uint64_t us = (uint64_t)((to.tv_sec - from.tv_sec) * 1000000 + (to.tv_nsec - from.tv_nsec) / 1000);
    return us ? us : 1;
}

bool bloodcast_gpu_by_hand(BloodcastGpu *g, void (*paint)(void *, int, int), void *data) {
    if (!g || !current(g)) return false;
    if (g->surface == EGL_NO_SURFACE) return paint(data, frame_w(g), frame_h(g)), true;
    Gl *gl = g->s->gl;
    if (!p_eglMakeCurrent(gl->display, g->surface, g->surface, gl->context)) return false;
    if (!g->hurries) p_eglSwapInterval(gl->display, 0);
    g->hurries = true;
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    p_glBindVertexArray(g->s->vao);
    paint(data, frame_w(g), frame_h(g));
    return p_eglSwapBuffers(gl->display, g->surface);
}

BloodcastHaze bloodcast_gpu_haze(BloodcastGpu *g, float soft) {
    const BehindPicture *b = g ? bloodcast_behind_picture(g->behind) : NULL;
    if (!b || !g->desktop || !current(g)) return (BloodcastHaze){};
    const float w = (float)g->desktop_w, h = (float)g->desktop_h;
    float reach;
    p_glBindVertexArray(g->s->vao);
    p_glBindBuffer(GL_ARRAY_BUFFER, g->s->stream);
    int level = bloodcast_gpu_soften(g->s, &g->soft, g->desktop, g->desktop_w, g->desktop_h, &(Box){0.0f, 0.0f, w, h}, 1, fmaxf(soft * b->scale, 1.0f), &reach);
    // The smaller pictures end a little later than what they are made of.
    const float one = (float)(1 << level), all_w = (float)g->soft.level[level].w * one, all_h = (float)g->soft.level[level].h * one;
    return (BloodcastHaze){.sharp = g->desktop, .blurred = level ? g->soft.level[level].tex : 0,
        .sharp_at = {b->x / w, b->y / h, b->scale / w, b->scale / h}, .blurred_at = {b->x / all_w, b->y / all_h, b->scale / all_w, b->scale / all_h}};
}

static void drop_flow(BloodcastGpu *g) {
    for (int i = 0; i < 2; i++) {
        bloodcast_gpu_drop_soft(&g->flow.soft[i]);
        drop(&g->flow.pane[i]);
        g->flow.level[i] = -1;
    }
}

void bloodcast_gpu_flow(BloodcastGpu *g, const BloodcastFlow *at, const BloodcastLook *of) {
    if (!g) return;
    if (!at || !g->flow.on) { if (current(g)) drop_flow(g); }
    g->flow.on = at != NULL;
    if (at) g->flow.at = *at;
    if (at && of) g->flow.looks[1] = *of;
}

bool bloodcast_gpu_again(BloodcastGpu *g) {
    return g && g->drew && g->scene.fbo && g->under.fbo && g->surface != EGL_NO_SURFACE && current(g) && onto_window(g);
}

uint64_t bloodcast_gpu_read(BloodcastGpu *g, uint8_t *out, uint64_t cap, uint32_t *w, uint32_t *h) {
    if (!g || !g->drew || !current(g)) return 0;
    int m = margin(g), pw = frame_w(g) + 2 * m, ph = frame_h(g) + 2 * m;
    uint64_t size = (uint64_t)pw * (uint64_t)ph * 4;
    *w = (uint32_t)pw;
    *h = (uint32_t)ph;
    if (size > cap || !out || !bloodcast_gpu_picture(&g->shot, pw, ph, GL_RGBA8)) return 0;
    p_glBindVertexArray(g->s->vao);
    draw_window(g, g->shot.fbo, false);
    p_glPixelStorei(GL_PACK_ALIGNMENT, 4);
    p_glReadPixels(0, 0, pw, ph, GL_RGBA, GL_UNSIGNED_BYTE, out);
    drop(&g->shot);
    for (uint64_t i = 0; i < size; i += 4) {
        uint32_t a = out[i + 3];
        if (a && a < 255) for (int c = 0; c < 3; c++) { uint32_t v = (out[i + (uint64_t)c] * 255u + a / 2) / a; out[i + (uint64_t)c] = (uint8_t)(v > 255 ? 255 : v); }
    }
    return size;
}

// --- Images

static const uint8_t *premultiplied(const uint8_t *rgba, uint64_t len) {
    static uint8_t back[4097];
    uint64_t first = 3;
    while (first < len && rgba[first] == 255) first += 4;
    if (first >= len) return rgba;
    if (!back[4096]) for (int i = 0; i <= 4096; i++) { float l = (float)i / 4096.0f; back[i] = (uint8_t)lroundf(255.0f * (l <= 0.0031308f ? l * 12.92f : 1.055f * powf(l, 1.0f / 2.4f) - 0.055f)); }
    uint8_t *to = malloc(len);
    if (!to) return NULL;
    for (uint64_t i = 0; i < len; i += 4) {
        float a = (float)rgba[i + 3] / 255.0f;
        for (uint64_t c = 0; c < 3; c++) to[i + c] = rgba[i + 3] == 255 ? rgba[i + c] : back[(int)(bloodcast_gpu_linear(rgba[i + c]) * a * 4096.0f + 0.5f)];
        to[i + 3] = rgba[i + 3];
    }
    return to;
}

uint64_t bloodcast_gpu_image(BloodcastGpu *g, uint32_t id, const uint8_t *rgba, uint64_t len, uint32_t w, uint32_t h) {
    if (!g || !rgba || !w || !h || w > 4096 || h > 4096 || len < (uint64_t)w * h * 4 || !current(g)) return 0;
    len = (uint64_t)w * h * 4;
    // 0 asks for a new one, by the first number that is free.
    if (!id) do id++; while (find_image(g, id));
    Image *i = (Image *)find_image(g, id);
    if (!i) {
        if (g->image_count == g->image_cap) {
            uint32_t cap = g->image_cap ? g->image_cap * 2 : 64;
            Image *all = realloc(g->images, cap * sizeof *all);
            if (!all) return 0;
            g->images = all;
            g->image_cap = cap;
        }
        i = &g->images[g->image_count++];
        *i = (Image){.id = id, .tex = bloodcast_gpu_texture(id & IMAGE_EXTERNAL ? GL_LINEAR : GL_LINEAR_MIPMAP_LINEAR)};
    }
    const uint8_t *ready = premultiplied(rgba, len);
    if (!ready) return 0;
    bloodcast_gpu_bind(0, i->tex);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    // The next picture of a film takes the place of the last one. It has the size that it is shown at.
    if (id & IMAGE_EXTERNAL && i->w == w && i->h == h) p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, (GLsizei)w, (GLsizei)h, GL_RGBA, GL_UNSIGNED_BYTE, ready);
    else p_glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, (GLsizei)w, (GLsizei)h, 0, GL_RGBA, GL_UNSIGNED_BYTE, ready);
    if (!(id & IMAGE_EXTERNAL)) p_glGenerateMipmap(GL_TEXTURE_2D);
    if (ready != rgba) free((void *)ready);
    i->w = w;
    i->h = h;
    return id;
}

void bloodcast_gpu_image_release(BloodcastGpu *g, uint32_t id) {
    Image *i = g ? (Image *)find_image(g, id) : NULL;
    if (!i || !current(g)) return;
    p_glDeleteTextures(1, &i->tex);
    *i = g->images[--g->image_count];
}

// --- Windows

static struct wl_egl_window *(*wl_create)(void *surface, int w, int h);
static void (*wl_resize)(struct wl_egl_window *, int w, int h, int dx, int dy);
static void (*wl_destroy)(struct wl_egl_window *);

static bool open_wayland(void) {
    if (wl_destroy) return true;
    void *lib = dlopen("libwayland-egl.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return false;
    wl_create = (typeof(wl_create))dlsym(lib, "wl_egl_window_create");
    wl_resize = (typeof(wl_resize))dlsym(lib, "wl_egl_window_resize");
    wl_destroy = (typeof(wl_destroy))dlsym(lib, "wl_egl_window_destroy");
    return wl_create && wl_resize && wl_destroy;
}

static Shared *share(GlPlatform on, void *native, const char **why) {
    Shared *s = g_shared[on];
    if (!s) {
        s = calloc(1, sizeof *s);
        if (!s) return NULL;
        bloodcast_hurry();
        if (!(s->gl = bloodcast_gl(on, native, why))) { free(s); return NULL; }
        p_glGenVertexArrays(1, &s->vao);
        p_glGenBuffers(1, &s->stream);
        g_shared[on] = s;
    }
    s->windows++;
    return s;
}

static void let_go(Shared *s) {
    if (--s->windows) return;
    for (int i = 0; i < 3; i++) if (g_shared[i] == s) g_shared[i] = NULL;
    bloodcast_gl_close(s->gl);
    free(s);
}

BloodcastGpu *bloodcast_gpu_create(const BloodcastSurface *on, const char **why) {
    static const char *nobody;
    if (!why) why = &nobody;
    *why = "out of memory";
    BloodcastGpu *g = calloc(1, sizeof *g);
    if (!g) return NULL;
    g->on = *on;
    g->look = (BloodcastLook){.panel_radius = 0.0f};
    g->under_stale = true;
    g->flow.level[0] = g->flow.level[1] = -1;
    g->behind = bloodcast_behind_open(on->kind, on->display);
    GlPlatform platform = on->kind == BLOODCAST_GPU_X11 ? ON_X11 : on->kind == BLOODCAST_GPU_WAYLAND ? ON_WAYLAND : ON_NOTHING;
    void *native = platform == ON_X11 ? bloodcast_x11_display() : on->display;
    if (platform == ON_X11 && !native) { *why = "no X display"; goto failed; }
    if (!(g->s = share(platform, native, why))) goto failed;
    if (platform != ON_NOTHING) {
        void *window = NULL;
        unsigned long xid = on->window;
        if (platform == ON_X11) window = &xid;
        else if (open_wayland()) window = g->wl_window = wl_create(on->surface, frame_w(g) + 2 * margin(g), frame_h(g) + 2 * margin(g));
        if (!window) { *why = "no libwayland-egl"; goto failed; }
        g->surface = bloodcast_gl_surface(g->s->gl, platform == ON_X11 ? (void *)xid : window, on->visual, on->alpha);
        if (g->surface == EGL_NO_SURFACE || !current(g)) { *why = "no surface to draw on"; goto failed; }
    }
    *why = NULL;
    return g;
failed:
    bloodcast_gpu_destroy(g);
    return NULL;
}

static void take_behind(BloodcastGpu *g);

void bloodcast_gpu_prepare(BloodcastGpuKind kind, void *display) {
    const char *why;
    GlPlatform platform = kind == BLOODCAST_GPU_X11 ? ON_X11 : ON_WAYLAND;
    void *native = platform == ON_X11 ? bloodcast_x11_display() : display;
    Shared *s = native ? share(platform, native, &why) : NULL;
    if (!s) return;
    // What is drawn without a window goes through the windows' driver too.
    g_shared[ON_NOTHING] = s;
    BloodcastSurface on = {.kind = BLOODCAST_GPU_OFFSCREEN, .w_pt = 240.0f, .h_pt = 160.0f, .scale = 1.0f, .margin_pt = 40.0f, .alpha = true};
    BloodcastGpu *g = bloodcast_gpu_create(&on, &why);
    static uint8_t white[100 * 100 * 4];
    memset(white, 255, sizeof white);
    // Sizes that are a power of two are a case of their own.
    uint32_t images[] = {g ? bloodcast_gpu_image(g, 0, white, 40 * 40 * 4, 40, 40) : 0, g ? bloodcast_gpu_image(g, 0, white, 64 * 64 * 4, 64, 64) : 0};
    if (images[0] && images[1]) {
        const H4 round = {8.0f, 8.0f, 8.0f, 8.0f}, ink = {0.5f, 0.5f, 0.5f, 0.5f};
        const F4 box = {20.0f, 20.0f, 60.0f, 24.0f}, whole = {0.0f, 0.0f, 1.0f, 1.0f};
        const uint32_t over = FLAG_SQUIRCLE | FLAG_OVERLAY;
        const QuadInst quads[] = {
            {.rect = box, .kind = QUAD_RECT, .flags = FLAG_SQUIRCLE, .radii = round, .fill = ink},
            {.rect = box, .kind = QUAD_GLASS_PILL, .flags = over, .radii = round, .border = {1.0f, GLASS_REGULAR, 0.0f, 1.0f}},
        };
        const TriInst tri = {.a = {20.0f, 60.0f}, .b = {40.0f, 60.0f}, .c = {20.0f, 80.0f}, .ink_a = ink, .ink_b = ink, .ink_c = ink, .meta = {NO_CLIP}};
        const StrokeInst stroke = {.ctrl = {20.0f, 60.0f, 40.0f, 60.0f}, .end_w = {60.0f, 80.0f, 2.0f}, .ink = ink, .meta = {NO_CLIP}};
        const ImageInst pictures[] = {{.rect = box, .uv = whole, .tint = ink, .image = images[0]}, {.rect = box, .uv = whole, .tint = ink, .image = images[1]}};
        const TextRun run = {.rect = {20.0f, 100.0f, 200.0f, 20.0f}, .byte_len = 9, .size_milli = 13 * 16, .rgba = {255, 255, 255, 255}};
        const BloodcastFrame f = {quads, 2, &tri, 1, &run, 1, (const uint8_t *)"Bloodcast", 9, &stroke, 1, pictures, 2, NULL, 0};
        BloodcastLook look = {.panel_radius = 20.0f, .scrim = {0.0f, 0.0f, 0.0f, 0.5f}, .backdrop = true, .fade = {.whole = 40.0f, .wide = 240.0f}};
        bloodcast_gpu_look(g, &look);
        bloodcast_behind_pretend(g->behind, white, 100, 100, 0.0f, 0.0f, 0.4f);
        take_behind(g);
        // As the screen's own pictures come.
        if (!bloodcast_gl_slow()) p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_BLUE), p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
        bloodcast_gpu_present(g, &f);
        look.backdrop = false;
        bloodcast_gpu_look(g, &look);
        // And in the order of a window's colors.
        if (bloodcast_gpu_present(g, &f) && bloodcast_gpu_picture(&g->shot, 320, 240, GL_BGRA_EXT)) {
            draw_window(g, g->shot.fbo, true);
            const BloodcastFlow flow = {.w = 240.0f, .h = 160.0f, .radius = 20.0f, .other = 0.5f, .side = 1.0f, .page = 1.0f, .seen = 1.0f, .shade = 1.0f};
            bloodcast_gpu_flow(g, &flow, &look);
            draw_window(g, g->shot.fbo, true);
            p_glFinish();
            drop(&g->shot);
        }
    }
    bloodcast_gpu_destroy(g);
    let_go(s);
}

static void drop_pictures(BloodcastGpu *g) {
    drop(&g->scene);
    drop(&g->layer);
    drop(&g->under);
    drop(&g->grab);
    bloodcast_gpu_drop_soft(&g->soft);
    drop(&g->around);
    drop(&g->turn.was);
    bloodcast_gpu_drop_soft(&g->near);
    bloodcast_gpu_drop_pane(g);
    drop_flow(g);
    g->near_level = 0;
    if (g->desktop) p_glDeleteTextures(1, &g->desktop);
    g->desktop = 0;
    g->under_stale = true;
}

void bloodcast_gpu_destroy(BloodcastGpu *g) {
    if (!g) return;
    if (g->s) {
        Gl *gl = g->s->gl;
        if (p_eglMakeCurrent(gl->display, EGL_NO_SURFACE, EGL_NO_SURFACE, gl->context)) {
            drop_pictures(g);
            for (uint32_t i = 0; i < g->image_count; i++) p_glDeleteTextures(1, &g->images[i].tex);
        }
        if (g->surface != EGL_NO_SURFACE) p_eglDestroySurface(gl->display, g->surface);
        if (g->wl_window) wl_destroy(g->wl_window);
        let_go(g->s);
    }
    bloodcast_behind_close(g->behind);
    free(g->images);
    free(g);
}

void bloodcast_gpu_resize(BloodcastGpu *g, float w_pt, float h_pt, float scale, float margin_pt) {
    if (!g) return;
    g->on.w_pt = w_pt;
    g->on.h_pt = h_pt;
    g->on.scale = scale;
    g->on.margin_pt = margin_pt;
    g->under_stale = true;
    if (g->wl_window) wl_resize(g->wl_window, frame_w(g) + 2 * margin(g), frame_h(g) + 2 * margin(g), 0, 0);
}

uint32_t bloodcast_gpu_x11_visual(void) {
    void *display = bloodcast_x11_display();
    const char *why;
    Shared *s = display ? share(ON_X11, display, &why) : NULL;
    // The window that asked comes next, and shares what is open now.
    uint32_t visual = s ? bloodcast_gl_visual(s->gl, bloodcast_x11_depth, display) : 0;
    if (s) s->windows--;
    return visual;
}

void bloodcast_gpu_look(BloodcastGpu *g, const BloodcastLook *look) {
    if (!g || memcmp(&g->look, look, sizeof *look) == 0) return;
    if (look->backdrop && !g->look.backdrop) bloodcast_behind_expect(g->behind);
    // Rows that fade elsewhere leave the glass under them as it is, and it takes the longest to draw.
    g->look.fade = look->fade;
    g->look.swing = look->swing;
    if (memcmp(&g->look, look, sizeof *look) == 0) return;
    if (g->look.settings != look->settings && g->layer.fbo && current(g)) drop(&g->layer);
    g->look = *look;
    g->under_stale = true;
    g->flow.level[0] = -1;
}

// --- What lies behind the window

static void take_behind(BloodcastGpu *g) {
    const BehindPicture *b = bloodcast_behind_picture(g->behind);
    if (!b || !b->pixels || !current(g)) return;
    if (!g->desktop || g->desktop_w != b->w || g->desktop_h != b->h) {
        if (g->desktop) p_glDeleteTextures(1, &g->desktop);
        g->desktop = bloodcast_gpu_texture(GL_LINEAR);
        p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, b->w, b->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        g->desktop_w = b->w;
        g->desktop_h = b->h;
    }
    bloodcast_gpu_bind(0, g->desktop);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, b->bgr ? GL_BLUE : GL_RED);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, b->bgr ? GL_RED : GL_BLUE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, bloodcast_gl_slow() ? GL_ALPHA : GL_ONE);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, b->w, b->h, GL_RGBA, GL_UNSIGNED_BYTE, b->pixels);
    bloodcast_behind_taken(g->behind);
    g->under_stale = true;
    g->flow.level[0] = g->flow.level[1] = -1;
}

void bloodcast_gpu_place(BloodcastGpu *g, const char *output, float x, float y, float shrink) {
    if (!g) return;
    BehindPlace at = {.x = x, .y = y, .w = g->on.w_pt, .h = g->on.h_pt, .scale = g->on.scale, .margin = g->on.margin_pt, .shrink = shrink, .roams = g->on.roams};
    snprintf(at.output, sizeof at.output, "%s", output ? output : "");
    bloodcast_behind_place(g->behind, &at);
    g->under_stale = true;
}

void bloodcast_gpu_before_show(BloodcastGpu *g) {
    if (g && g->look.backdrop && bloodcast_behind_look(g->behind)) take_behind(g);
}

// Hands on what lay behind the window, for the next one that opens in its place.
static void leave_behind(BloodcastGpu *g) {
    uint8_t *own = g->desktop && bloodcast_behind_picture(g->behind) ? malloc((size_t)g->desktop_w * (size_t)g->desktop_h * 4) : NULL;
    GLuint fbo = 0;
    if (!own) return;
    p_glGenFramebuffers(1, &fbo);
    p_glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g->desktop, 0);
    p_glPixelStorei(GL_PACK_ALIGNMENT, 4);
    p_glReadPixels(0, 0, g->desktop_w, g->desktop_h, GL_RGBA, GL_UNSIGNED_BYTE, own);
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    p_glDeleteFramebuffers(1, &fbo);
    bloodcast_behind_leave(g->behind, own);
}

void bloodcast_gpu_step_aside(BloodcastGpu *g) { if (g && current(g)) leave_behind(g); }

void bloodcast_gpu_carry(BloodcastGpu *g) {
    if (!g || !bloodcast_behind_narrow(g->behind) || !current(g)) return;
    leave_behind(g);
    if (bloodcast_behind_widen(g->behind)) take_behind(g);
}

void bloodcast_gpu_after_hide(BloodcastGpu *g) {
    if (!g) return;
    if (current(g)) leave_behind(g);
    bloodcast_behind_forget(g->behind);
    if (current(g)) drop_pictures(g);
}

bool bloodcast_gpu_backdrop_changed(BloodcastGpu *g) {
    if (!g || !g->look.backdrop || !bloodcast_behind_changed(g->behind)) return false;
    take_behind(g);
    return true;
}

int bloodcast_gpu_backdrop_fd(BloodcastGpu *g) { return g ? bloodcast_behind_fd(g->behind) : -1; }
bool bloodcast_gpu_swings(BloodcastGpu *g) { return g && g->look.backdrop && !g->look.more_contrast && !bloodcast_gl_slow() && bloodcast_behind_picture(g->behind); }
bool bloodcast_gpu_wants_blur(BloodcastGpu *g) { return g && g->look.backdrop && !bloodcast_behind_picture(g->behind); }
Behind *bloodcast_gpu_behind(BloodcastGpu *g) { return g->behind; }
