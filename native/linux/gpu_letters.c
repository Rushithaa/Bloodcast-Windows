// The letters of a frame: each is drawn once into a picture that all share, and every line is set from there.
#include "gpu_parts.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static bool atlas_make(Atlas *a, uint32_t size, bool color) {
    if (a->tex) p_glDeleteTextures(1, &a->tex);
    a->tex = bloodcast_gpu_texture(GL_LINEAR);
    a->size = size;
    a->x = a->y = a->row = 0;
    uint8_t *none = calloc(size, (size_t)size * (color ? 4 : 1)); // the room between letters has to be empty
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    p_glTexImage2D(GL_TEXTURE_2D, 0, color ? GL_SRGB8_ALPHA8 : GL_R8, (GLsizei)size, (GLsizei)size, 0, color ? GL_RGBA : GL_RED, GL_UNSIGNED_BYTE, none);
    free(none);
    return none != NULL;
}

static bool atlas_take(Atlas *a, uint32_t w, uint32_t h, uint32_t *x, uint32_t *y) {
    if (w + 2 > a->size) return false;
    if (a->x + w + 2 > a->size) { a->x = 0; a->y += a->row; a->row = 0; }
    if (a->y + h + 2 > a->size) return false;
    *x = a->x + 1;
    *y = a->y + 1;
    a->x += w + 2;
    if (h + 2 > a->row) a->row = h + 2;
    return true;
}

void bloodcast_gpu_forget_letters(Shared *s) {
    memset(s->glyphs, 0, sizeof s->glyphs);
    s->glyph_count = 0;
}

// NULL when the atlas is full: then it grows, and the frame's letters start over.
static const Glyph *glyph(Shared *s, uint16_t font, uint32_t gid, uint32_t quarter, bool heavy, bool *full) {
    uint64_t key = bloodcast_text_key(font) << 3 | (heavy ? 4u : 0u) | quarter | 1ull << 63;
    uint64_t hash = (key ^ (uint64_t)gid << 40) * 0x9E3779B97F4A7C15ull;
    uint32_t at = (uint32_t)(hash >> 40) & (GLYPHS - 1);
    while (s->glyphs[at].key) {
        if (s->glyphs[at].key == key && s->glyphs[at].gid == gid) return &s->glyphs[at];
        at = (at + 1) & (GLYPHS - 1);
    }
    if (s->glyph_count > GLYPHS * 3 / 4) { *full = true; return NULL; }
    Raster r;
    if (!bloodcast_text_raster(font, gid, quarter, heavy, &r)) r = (Raster){0};
    Glyph g = {.key = key, .gid = gid, .left = (int16_t)r.left, .top = (int16_t)r.top, .color = r.color};
    if (r.w) {
        Atlas *a = r.color ? &s->pictures : &s->letters;
        if (!a->tex && !atlas_make(a, 512, r.color)) return NULL;
        uint32_t x, y;
        if (!atlas_take(a, r.w, r.h, &x, &y)) {
            uint32_t size = a->size < 2048 ? a->size * 2 : a->size;
            bloodcast_gpu_forget_letters(s);
            atlas_make(a, size, r.color);
            if (a == &s->letters && s->pictures.tex) atlas_make(&s->pictures, s->pictures.size, true);
            else if (a == &s->pictures && s->letters.tex) atlas_make(&s->letters, s->letters.size, false);
            *full = true;
            return NULL;
        }
        bloodcast_gpu_bind(0, a->tex);
        p_glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, (GLint)x, (GLint)y, (GLsizei)r.w, (GLsizei)r.h, r.color ? GL_RGBA : GL_RED, GL_UNSIGNED_BYTE, r.pixels);
        g.x = (uint16_t)x; g.y = (uint16_t)y; g.w = (uint16_t)r.w; g.h = (uint16_t)r.h;
    }
    s->glyphs[at] = g;
    s->glyph_count++;
    return &s->glyphs[at];
}

void *bloodcast_gpu_more(Bytes *b, size_t size) {
    if (b->len + size > b->cap) {
        size_t cap = b->cap ? b->cap : 65536;
        while (cap < b->len + size) cap *= 2;
        uint8_t *grown_bytes = realloc(b->bytes, cap);
        if (!grown_bytes) return NULL;
        b->bytes = grown_bytes;
        b->cap = cap;
    }
    void *at = b->bytes + b->len;
    b->len += size;
    return at;
}

static void put(Pen *p, const Shaped *g, float x, float base) {
    if (p->full || !isfinite(x) || !isfinite(base)) return;
    bool large = bloodcast_text_large(g->font);
    float at = large ? roundf(x) : floorf(x);
    uint32_t quarter = large ? 0 : (uint32_t)floorf((x - at) * 4.0f) & 3u;
    const Glyph *e = glyph(p->s, g->font, g->gid, quarter, p->heavy, &p->full);
    if (!e || !e->w) return;
    // At rest a letter stands on a whole pixel, in one of four shapes for the part of one. In motion it moves on
    // smoothly from there, and lets go of what the rounding took by as much as the run is `loose`.
    float line = roundf(base - g->dy);
    float px = at + e->left + p->shift_x + p->loose * (x - at - 0.25f * (float)quarter);
    float py = line - e->top + p->shift_y + p->loose * (base - g->dy - line);
    GlyphInst *i = bloodcast_gpu_more(p->out, sizeof *i);
    if (!i) return;
    *i = p->base;
    i->place[0] = px * p->zoom_x; i->place[1] = py * p->zoom_y;
    i->place[2] = e->w * p->zoom_x; i->place[3] = e->h * p->zoom_y;
    i->cell[0] = e->x; i->cell[1] = e->y; i->cell[2] = e->w; i->cell[3] = e->h;
    if (e->color) i->info[1] |= 4u;
}

static void put_range(Pen *p, const Shaped *g, uint32_t from, uint32_t to, float x, float base) {
    for (uint32_t i = from; i < to; i++) {
        put(p, &g[i], x + g[i].dx, base);
        x += g[i].adv;
    }
}

// How far a line that leaves `room` in its box starts from the left.
static float aside(const TextRun *r, float room) {
    uint32_t align = r->align & 3u;
    return room > 0.0f && align ? room * (align == 1 ? 0.5f : 1.0f) : 0.0f;
}

static void put_line(Pen *p, const TextRun *r, const uint8_t *s, float scale, const FontMetrics *m) {
    uint32_t n, keep;
    float width, box = r->rect.z * scale, x = r->rect.x * scale, dots_w = 0.0f;
    const Shaped *g = bloodcast_text_shape(r->face, r->size_milli, scale, s, r->byte_len, &n, &width);
    Shaped dots;
    keep = n;
    uint32_t from = 0;
    Runs runs;
    if (width > box + scale && r->rect.z > 20.0f && bloodcast_text_ellipsis(r->face, r->size_milli, scale, &dots)) {
        dots_w = dots.adv;
        width = 0.0f;
        // It ends on the left when it runs from the right.
        if (bloodcast_text_turns(s, r->byte_len, &runs) && runs == RUNS_LEFT) {
            for (from = n; from && width + g[from - 1].adv <= box - dots_w; from--) width += g[from - 1].adv;
        } else for (keep = 0; keep < n && width + g[keep].adv <= box - dots_w; keep++) width += g[keep].adv;
        width += dots_w;
    }
    x += aside(r, box - width);
    float up = r->align & RUN_TRIM_CAP ? m->cap : m->ascent - m->descent;
    float base = r->rect.y * scale + (r->rect.w * scale + up) * 0.5f;
    if (from) put(p, &dots, x, base);
    put_range(p, g, from, keep, x + (from ? dots_w : 0.0f), base);
    if (keep < n) put(p, &dots, x + width - dots_w, base);
}

// A paragraph with words that run from right to left. It breaks in the order in which it is read, and each line is put in
// order by itself. `base` is where its first line stands, and then the line after it.
static void put_turned(Pen *p, const TextRun *r, const uint8_t *s, uint32_t len, Runs runs, float scale, const FontMetrics *m, float *base) {
    float x = r->rect.x * scale, box = r->rect.z * scale, bottom = (r->rect.y + r->rect.w) * scale, width;
    uint32_t n;
    const Shaped *g = bloodcast_text_shape(r->face, r->size_milli, scale, s, len, &n, &width);
    // How much room the letters from each byte on take.
    float *room = calloc(len, sizeof *room);
    if (!room) return;
    for (uint32_t i = 0; i < n; i++) room[g[i].cluster] += g[i].adv;
    for (uint32_t start = 0, next; start < len && *base + m->descent <= bottom + 0.5f; start = next, *base += m->line) {
        uint32_t i = start, gap = UINT32_MAX;
        float w = 0.0f;
        for (; i < len; i++) {
            bool space = s[i] == ' ' || s[i] == '\t';
            if (room[i] > 0.0f && w + room[i] > box && i > start) {
                if (space && gap != i - 1) gap = i;
                break;
            }
            if (space) gap = i;
            w += room[i];
        }
        uint32_t end = next = i;
        if (i < len && gap != UINT32_MAX && gap > start) { end = gap; next = gap + 1; }
        g = bloodcast_text_shape_piece(r->face, r->size_milli, scale, s + start, end - start, runs, &n, &width);
        put_range(p, g, 0, n, x + aside(r, box - width), *base);
    }
    free(room);
}

// More than two lines high: each paragraph breaks at its spaces.
static void put_wrapped(Pen *p, const TextRun *r, const uint8_t *s, float scale, const FontMetrics *m) {
    float x = r->rect.x * scale, box = r->rect.z * scale, bottom = (r->rect.y + r->rect.w) * scale;
    float base = r->rect.y * scale + m->line - m->descent;
    for (uint32_t from = 0, to; from <= r->byte_len; from = to + 1) {
        for (to = from; to < r->byte_len && s[to] != '\n'; to++) {}
        uint32_t n = 0, start = 0;
        float width;
        Runs runs;
        if (bloodcast_text_turns(s + from, to - from, &runs)) {
            put_turned(p, r, s + from, to - from, runs, scale, m, &base);
            if (base + m->descent > bottom + 0.5f) return;
            continue;
        }
        const Shaped *g = to > from ? bloodcast_text_shape(r->face, r->size_milli, scale, s + from, to - from, &n, &width) : NULL;
        bool *can = calloc(to - from + 1, sizeof *can);
        if (can && !bloodcast_text_breaks(s + from, to - from, can)) free(can), can = NULL;
        do {
            if (base + m->descent > bottom + 0.5f) break;
            uint32_t i = start, gap = UINT32_MAX, soft = start;
            float w = 0.0f;
            for (; i < n; i++) {
                bool space = s[from + g[i].cluster] == ' ' || s[from + g[i].cluster] == '\t';
                if (can && can[g[i].cluster] && i > start && g[i].cluster != g[i - 1].cluster) soft = i;
                if (w + g[i].adv > box && i > start) {
                    if (space && gap != i - 1) gap = i;
                    break;
                }
                if (space) gap = i;
                w += g[i].adv;
            }
            uint32_t end = i, next = i;
            if (i < n && soft > start && (gap == UINT32_MAX || soft > gap)) end = next = soft;
            else if (i < n && gap != UINT32_MAX && gap > start) { end = gap; next = gap + 1; }
            for (w = 0.0f, i = start; i < end; i++) w += g[i].adv;
            put_range(p, g, start, end, x + aside(r, box - w), base);
            base += m->line;
            start = next;
        } while (start < n);
        free(can);
        if (base + m->descent > bottom + 0.5f) return;
    }
}

float bloodcast_gpu_linear(uint8_t c) {
    static float table[256];
    if (!table[255]) for (int i = 0; i < 256; i++) table[i] = i <= 10 ? (float)i / 255.0f / 12.92f : powf(((float)i / 255.0f + 0.055f) / 1.055f, 2.4f);
    return table[c];
}

static bool is_box(F4 b) { return b.x != 0.0f || b.y != 0.0f || b.z != 0.0f || b.w != 0.0f; }
static bool is_finite(F4 b) { return isfinite(b.x) && isfinite(b.y) && isfinite(b.z) && isfinite(b.w); }

void bloodcast_gpu_put_letters(Pen *p, const TextRun *r, const BloodcastFrame *f, float scale) {
    if (r->size_milli == 0 || r->byte_len == 0 || (uint64_t)r->byte_off + r->byte_len > f->text_len || r->rgba[3] == 0) return;
    if (!is_finite(r->rect) || !(r->rect.z > 1.0f) || !(r->rect.w > 1.0f)) return;
    float sx = isfinite(r->shift.x) ? r->shift.x : 0.0f, sy = isfinite(r->shift.y) ? r->shift.y : 0.0f;
    uint32_t lanes[4];
    memcpy(lanes, &r->clip, sizeof lanes);
    bool indexed = r->align & RUN_CLIP_INDEX, banded = indexed && (r->align & RUN_BANDED);
    F4 clip = indexed ? (F4){0} : r->clip;
    uint32_t slot = NO_CLIP;
    p->zoom_x = p->zoom_y = 1.0f;
    if (indexed && !(banded && lanes[0] == NO_CLIP)) {
        if (lanes[0] >= f->clip_count) return;
        slot = lanes[0];
        clip = f->clips[slot].rect;
    }
    if (banded) {
        float zoom[2];
        memcpy(zoom, &lanes[2], sizeof zoom);
        if (isfinite(zoom[0]) && zoom[0] > 0.0f) p->zoom_x = p->zoom_y = zoom[0];
        if (isfinite(zoom[1]) && zoom[1] > 0.0f) p->zoom_y = zoom[1];
    }
    if (!is_finite(clip)) return;
    // Letters of other scripts reach further up and down than the line, which has the height of the first font.
    float over = (float)r->size_milli / 1000.0f * 0.45f * p->zoom_y;
    Box box = {r->rect.x + sx, r->rect.y + sy - over, r->rect.x + sx + r->rect.z, r->rect.y + sy + r->rect.w + over};
    if (is_box(clip)) box = (Box){fmaxf(box.x0, clip.x), fmaxf(box.y0, clip.y), fminf(box.x1, clip.x + clip.z), fminf(box.y1, clip.y + clip.w)};
    if (box.x1 - box.x0 <= 0.5f || box.y1 - box.y0 <= 0.5f) return;
    FontMetrics m;
    if (!bloodcast_text_font(r->face, r->size_milli, scale, &m)) return;
    float a = (float)r->rgba[3] / 255.0f;
    uint32_t how = r->align & RUN_ON_LIGHT ? 1u : r->align & RUN_ON_DARK ? 2u : 0u;
    if (r->fade_y > 0.0f && slot != NO_CLIP) how |= (uint32_t)lrintf(fminf(r->fade_y, 255.0f) * 64.0f) << 16;
    p->base = (GlyphInst){
        .box = {box.x0, box.y0, box.x1, box.y1},
        .ink = {(_Float16)(bloodcast_gpu_linear(r->rgba[0]) * a), (_Float16)(bloodcast_gpu_linear(r->rgba[1]) * a), (_Float16)(bloodcast_gpu_linear(r->rgba[2]) * a), (_Float16)a},
        .info = {slot, how},
    };
    p->shift_x = sx * scale / p->zoom_x;
    p->shift_y = sy * scale / p->zoom_y;
    p->loose = isfinite(r->loose) ? fminf(fmaxf(r->loose, 0.0f), 1.0f) : 0.0f;
    TextRun rest = *r;
    if (p->zoom_x != 1.0f || p->zoom_y != 1.0f) {
        rest.rect = r->rect / (F4){p->zoom_x, p->zoom_y, p->zoom_x, p->zoom_y};
        p->loose = 1.0f;
    }
    const uint8_t *s = f->text + r->byte_off;
    if (!(r->align & RUN_TRIM_CAP) && rest.rect.w > (float)r->size_milli / 16.0f * 2.2f) put_wrapped(p, &rest, s, scale, &m);
    else put_line(p, &rest, s, scale, &m);
}
