// The glass of a frame: that of its controls, and that of the whole window, which bends what lies behind it.
#include "gpu_parts.h"
#include <math.h>

// Pieces that lie in each other are one. Closer than 9 points two reach for each other, and closer than half of that they
// touch, as in the glass of a Mac that is told 9 (settings_mac.m). Only what stands on one line and is equally high.
#define TOGETHER_PT 9.0f
bool bloodcast_gpu_level_with(const QuadInst *a, const QuadInst *b) {
    return fabsf(a->rect.y - b->rect.y) < 1.0f && fabsf(a->rect.w - b->rect.w) < 1.0f;
}

Run bloodcast_gpu_run_of(const QuadInst *q, uint32_t count) {
    Run r = {0};
    float from[PIECES], upto[PIECES];
    int n = 0;
    for (uint32_t i = 0; i < count; i++) {
        const float x = q[i].rect.x, end = x + q[i].rect.z;
        int at = n++;
        for (; at > 0 && from[at - 1] > x; at--) from[at] = from[at - 1], upto[at] = upto[at - 1];
        from[at] = x;
        upto[at] = end;
    }
    const float high = q[0].rect.w;
    for (int i = 0; i < n; i++) {
        float *last = r.count ? r.each[r.count - 1] : NULL;
        const float gap = last ? from[i] - last[1] : 0;
        if (last && gap <= -high) {
            last[1] = fmaxf(last[1], upto[i]);
            continue;
        }
        float *it = r.each[r.count++];
        it[0] = from[i];
        it[1] = upto[i];
        it[2] = !last ? 0 : TOGETHER_PT * (gap > 0 ? fminf(1, fmaxf(0, (TOGETHER_PT - gap) / 3.0f)) : 1.0f + gap / high);
    }
    r.x = r.each[0][0];
    r.w = r.each[r.count - 1][1] - r.x;
    return r;
}

static const Program *use_glass(BloodcastGpu *g, Pass pass, GlassKind kind) {
    const Program *p = bloodcast_gpu_use(g->s, pass, g->on.w_pt, g->on.h_pt, g->on.scale);
    if (!p) return NULL;
    Optics o = bloodcast_glass_of(&g->look, kind);
    p_glUniform4fv(p->optics, sizeof o / 16, (const GLfloat *)&o);
    p_glUniform4f(p->cast, o.cast_blur, 0.0f, 0.0f, 0.0f);
    p_glUniform4f(p->wide, 0.0f, 0.0f, 0.0f, 0.0f);
    p_glUniform1f(p->panel, 0.0f);
    p_glUniform4f(p->run, 0.0f, 0.0f, 0.0f, 0.0f);
    return p;
}

#define AROUND_PT 64.0f // how much of the desktop beside the panel throws light on glass near its edge
#define AROUND_BY 4.0f  // points per pixel of the picture for it

static void say_run(const Program *p, const Run *r) {
    if (!r) return;
    p_glUniform4f(p->run, (float)r->count, r->x, r->w, 0.0f);
    p_glUniform4fv(p->pieces, r->count, r->each[0]);
}

static void draw_shadow(BloodcastGpu *g, size_t at, uint32_t count, GlassKind kind, const Run *run, const Optics *o) {
    const Program *p = o->cast > 0.0f || o->side != 0.0f ? use_glass(g, P_GLASS_SHADOW, kind) : NULL;
    if (!p) return;
    say_run(p, run);
    bloodcast_gpu_draw(P_QUAD, at, count);
}

// Pieces of glass that don't lie on each other, or one that `run` makes of them. What is under them is drawn already:
// they bend a copy of it.
void bloodcast_gpu_draw_glass(BloodcastGpu *g, const QuadInst *q, size_t at, uint32_t count, GlassKind kind, const Run *run) {
    float scale = g->on.scale;
    QuadInst all;
    if (run) {
        all = q[0];
        all.rect.x = run->x;
        all.rect.z = run->w;
        q = &all;
        count = 1;
    }
    bloodcast_gpu_lay_down(g, false);
    Optics o = bloodcast_glass_of(&g->look, kind);
    // A lens sees beyond its edge, where its own ring and shadow must not be yet.
    const bool lens = o.bend < 0.0f;
    if (!lens) draw_shadow(g, at, count, kind, run, &o);
    if (!bloodcast_gpu_picture(&g->grab, g->scene.w, g->scene.h, GL_RGBA8)) return;
    Box boxes[TOGETHER];
    for (uint32_t i = 0; i < count; i++) boxes[i] = grown(quad_box(&q[i], scale), 2.0f);
    float reach = 0.0f;
    int level = 0;
    if (o.soft > 0.0f) {
        reach = 4.0f * o.soft * scale + 24.0f;
        for (uint32_t i = 0; i < count; i++) bloodcast_gpu_copy(&g->scene, &g->grab, grown(boxes[i], reach));
        level = bloodcast_gpu_soften(g->s, &g->soft, g->grab.tex, g->grab.w, g->grab.h, boxes, (int)count, o.soft * scale, &reach);
    } else for (uint32_t i = 0; i < count; i++) bloodcast_gpu_copy(&g->scene, &g->grab, grown(boxes[i], 40.0f * scale));
    const Program *p = use_glass(g, P_GLASS, kind);
    bloodcast_gpu_draw_into(&g->scene);
    if (p) {
        say_run(p, run);
        p_glDisable(GL_BLEND);
        bloodcast_gpu_bind(0, g->grab.tex);
        const Picture *soft = level ? &g->soft.level[level] : &g->grab;
        bloodcast_gpu_bind(4, soft->tex);
        p_glUniform4f(p->at, 0.0f, 0.0f, scale, scale);
        p_glUniform4f(p->part, (float)g->grab.w, (float)g->grab.h, level ? 1.0f / (float)(1 << level) : 0.0f, 0.0f);
        bool wide = kind == GLASS_REGULAR && g->near_level;
        bloodcast_gpu_bind(5, wide ? g->near.level[g->near_level].tex : soft->tex);
        p_glUniform4f(p->wide, AROUND_PT, wide ? 1.0f / (AROUND_BY * (float)(1 << g->near_level)) : 0.0f, 0.0f, 0.0f);
        bloodcast_gpu_draw(P_QUAD, at, count);
    }
    p_glEnable(GL_BLEND);
    if (lens) draw_shadow(g, at, count, kind, run, &o);
}

// --- The panel's glass, kept until what lies behind the window changes

// Light from what lies around gets into the glass on the panel, also from beside the window, as on a Mac.
static void look_around(BloodcastGpu *g, const BehindPicture *b, const Picture *desktop, int level) {
    g->near_level = 0;
    int w = (int)ceilf((g->on.w_pt + 2.0f * AROUND_PT) / AROUND_BY), h = (int)ceilf((g->on.h_pt + 2.0f * AROUND_PT) / AROUND_BY);
    if (!bloodcast_gpu_picture(&g->around, w, h, GL_RGBA8)) return;
    const Program *p = bloodcast_gpu_use(g->s, P_SMALLER, (float)w, (float)h, 1.0f);
    if (!p) return;
    bloodcast_gpu_draw_into(&g->around);
    float by = b->scale / (float)(1 << level), scale = g->on.scale, at = AROUND_PT / AROUND_BY;
    bloodcast_gpu_bind(0, desktop->tex);
    p_glUniform4f(p->part, (float)desktop->w, (float)desktop->h, (float)desktop->w, (float)desktop->h);
    p_glUniform4f(p->at, b->x / (float)(1 << level) - AROUND_PT * by, b->y / (float)(1 << level) - AROUND_PT * by, AROUND_BY * by, AROUND_BY * by);
    Box all = {0.0f, 0.0f, (float)w, (float)h};
    bloodcast_gpu_fill(p, all);
    bloodcast_gpu_bind(0, g->under.tex);
    p_glUniform4f(p->part, (float)g->under.w, (float)g->under.h, (float)g->under.w, (float)g->under.h);
    p_glUniform4f(p->at, -AROUND_PT * scale, -AROUND_PT * scale, AROUND_BY * scale, AROUND_BY * scale);
    bloodcast_gpu_fill(p, (Box){at, at, at + g->on.w_pt / AROUND_BY, at + g->on.h_pt / AROUND_BY});
    float reach;
    g->near_level = bloodcast_gpu_soften(g->s, &g->near, g->around.tex, w, h, &all, 1, 16.0f / AROUND_BY, &reach);
}

// What is behind the window, blurred for `rect` of it. Returns the level that is in, or 0 when nothing can be seen.
int bloodcast_gpu_soften_behind(BloodcastGpu *g, const BloodcastLook *l, Box rect, Softened *soft) {
    const BehindPicture *b = l->backdrop ? bloodcast_behind_picture(g->behind) : NULL;
    if (!b || !g->desktop) return 0;
    Box all = {b->x + rect.x0 * b->scale, b->y + rect.y0 * b->scale, b->x + rect.x1 * b->scale, b->y + rect.y1 * b->scale};
    float reach;
    all = grown(all, AROUND_PT * b->scale);
    return bloodcast_gpu_soften(g->s, soft, g->desktop, g->desktop_w, g->desktop_h, &all, 1, bloodcast_pane_of(l).soft * b->scale, &reach);
}

// Draws the glass of a window that takes `rect`, in points of the frame, and has round corners of `r`. The picture begins
// `aside` points before the frame on each side.
void bloodcast_gpu_draw_pane(BloodcastGpu *g, const BloodcastLook *l, const Picture *to, float aside, Box rect, float r, const Softened *soft, int level) {
    float a = l->scrim[3], scale = g->on.scale;
    GlassKind kind = l->clear ? GLASS_CLEAR : GLASS_REGULAR;
    QuadInst q = {.rect = {rect.x0 + aside, rect.y0 + aside, rect.x1 - rect.x0, rect.y1 - rect.y0}, .kind = QUAD_GLASS};
    q.radii = (H4){(_Float16)r, (_Float16)r, (_Float16)r, (_Float16)r};
    q.border = (H4){1.0f, (_Float16)kind, 0.0f, 1.0f};
    q.second_ink = (H4){(_Float16)l->clear_pt, (_Float16)l->scrim_low, 0.0f, 0.0f};
    for (int i = 0; i < 3; i++) q.fill[i] = (_Float16)(bloodcast_gpu_linear((uint8_t)lroundf(fminf(fmaxf(l->scrim[i], 0.0f), 1.0f) * 255.0f)) * a);
    q.fill.w = (_Float16)a;
    const struct { uint8_t lead[LEAD]; QuadInst q; } sent = {.q = q};
    p_glBufferData(GL_ARRAY_BUFFER, sizeof sent, &sent, GL_STREAM_DRAW);
    Optics o = bloodcast_pane_of(l);
    if (!level && l->blurs && !l->more_contrast) {
        // The compositor lays this over what it blurred, which comes to nearly the same colours.
        float through = (o.white - o.black) * o.ceiling_large * (1.0f - o.fill), flat = (o.black * (1.0f - o.fill) + o.fill) / (1.0f - through);
        o.face[0] = o.face[1] = o.face[2] = fminf(flat, 1.0f);
        o.face[3] = 1.0f - through;
    }
    p_glDisable(GL_BLEND);
    const Program *p = bloodcast_gpu_use(g->s, level ? P_GLASS : P_GLASS_PLAIN, (float)to->w / scale, (float)to->h / scale, scale);
    bloodcast_gpu_draw_into(to);
    if (!p) return;
    p_glUniform4fv(p->optics, sizeof o / 16, (const GLfloat *)&o);
    p_glUniform4f(p->wide, 0.0f, 0.0f, 0.0f, 0.0f);
    p_glUniform1f(p->panel, 1.0f);
    if (level) {
        const BehindPicture *b = bloodcast_behind_picture(g->behind);
        bloodcast_gpu_bind(0, g->desktop);
        bloodcast_gpu_bind(4, soft->level[level].tex);
        bloodcast_gpu_bind(5, soft->level[level].tex);
        p_glUniform4f(p->at, b->x - aside * b->scale, b->y - aside * b->scale, b->scale, b->scale);
        p_glUniform4f(p->part, (float)g->desktop_w, (float)g->desktop_h, 1.0f / (float)(1 << level), 0.0f);
    }
    bloodcast_gpu_draw(P_QUAD, LEAD, 1);
}

void bloodcast_gpu_drop_pane(BloodcastGpu *g) {
    bloodcast_gpu_drop_soft(&g->pane);
    g->pane_level = 0;
}

void bloodcast_gpu_draw_under(BloodcastGpu *g) {
    const BloodcastLook *l = &g->look;
    const bool stale = g->under_stale || !g->under.fbo || g->under.w != g->scene.w || g->under.h != g->scene.h;
    if ((!stale && g->swung == l->swing) || !bloodcast_gpu_picture(&g->under, g->scene.w, g->scene.h, GL_RGBA8)) return;
    g->under_stale = false;
    g->swung = l->swing;
    Box all = {0.0f, 0.0f, g->on.w_pt, g->on.h_pt};
    // While it swings only the bend is new, and what is behind it stays blurred as it is.
    if (stale || !g->pane_level) g->pane_level = bloodcast_gpu_soften_behind(g, l, all, &g->pane);
    bloodcast_gpu_draw_pane(g, l, &g->under, 0.0f, all, fmaxf(l->panel_radius, 0.0f), &g->pane, g->pane_level);
    if (stale) {
        g->near_level = 0;
        if (g->pane_level && !l->more_contrast) look_around(g, bloodcast_behind_picture(g->behind), &g->pane.level[g->pane_level], g->pane_level);
    }
    if (l->swing == 0.0f) bloodcast_gpu_drop_pane(g);
}
