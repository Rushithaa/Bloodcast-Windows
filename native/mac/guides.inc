// What stands in one line, and what only nearly does: the measuring behind the guides, see guides.m. It knows nothing of
// AppKit or Blood. It takes what is drawn as `Thing`s and what holds it as `Room`s, all in points from the upper left.
#ifdef _WIN32
// As much of it as the patterns below need: `*` for anything.
static int fnmatch(const char *p, const char *t, int unused) {
    for (; *p != '*'; p++, t++) if (*p != *t) return 1; else if (!*p) return 0;
    for (;; t++) { if (!fnmatch(p + 1, t, unused)) return 0; if (!*t) return 1; }
}
#else
#include <fnmatch.h>
#endif
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Closer than this is the same: Blood puts letters on quarters of a pixel. Further apart than `FAR` nobody takes it for a mistake.
#define SAME 0.45f
#define FAR 6.0f

enum { THING_TEXT, THING_ICON, THING_BOX };
enum { LAYER_STARTS, LAYER_ENDS, LAYER_MIDDLES, LAYER_BASELINES, LAYER_GAPS, LAYER_ROOMS, LAYERS };
static const char *const k_layers[LAYERS] = { "starts", "ends", "middles", "baselines", "gaps", "containers" };

typedef struct {
    float x, y, w, h;
    int parent; // -1 at the top
    char name[40];
} Room;

typedef struct {
    int kind;
    int room;           // the innermost one around it
    float x, y, w, h;   // its box in the layout
    float l, t, r, b;   // what can be seen of it
    float start, end;   // where letters of its font begin and end, or what can be seen of a picture
    float side;         // the room that its font leaves before and after a letter
    float middle;       // of its capital letters, or of what can be seen
    float base;         // of its first line, or NAN
    float radius;
    bool centered;
    bool lines;         // more than one
    char path[120];     // the names of the rooms around it, with # for a number
    char text[48];
} Thing;

typedef struct {
    int layer;
    int a, b;           // the things, or the box for b
    float at, to;       // the two places: across for starts, ends and gaps, down for the others
    float off;          // how far apart they are, always more than 0
    float score;
    int times;          // how often the same is in this picture
    const char *what;   // starts, ends, centers, middles, baselines, gaps, paddings, corners
    const char *why;    // the reason when it is meant to be so
} Miss;

typedef struct { int layer; float at, from, to; int count; } Shared;

typedef struct {
    Room *rooms; int room_count;
    Thing *things; int count;
    Miss *misses; int miss_count, miss_room;
    Shared *shared; int shared_count, shared_room;
} Guides;

// What is meant to be so. A pattern stands for the path of either of the two, and `*` for anything. Keep it short: what is not
// here is a mistake. The list says at its end how many were found, and a line that finds none any more can go.
static const struct { const char *what, *a, *b, *why; } k_meant[] = {
#include "guides_meant.inc"
    { NULL, NULL, NULL, NULL },
};

static void guides_free(Guides *g) { free(g->rooms); free(g->things); free(g->misses); free(g->shared); memset(g, 0, sizeof *g); }

static bool room_in(const Guides *g, int room, int outer) {
    for (; room >= 0; room = g->rooms[room].parent) if (room == outer) return true;
    return false;
}

// The room right below `outer` that leads to `room`.
static int branch(const Guides *g, int room, int outer) {
    while (room >= 0 && g->rooms[room].parent != outer) room = g->rooms[room].parent;
    return room;
}

// Whether both belong together: not one in the list and one in the pane beside it, or under it in a menu.
static bool same_pane(const Guides *g, const Thing *a, const Thing *b) {
    int common = a->room;
    while (common >= 0 && !room_in(g, b->room, common)) common = g->rooms[common].parent;
    if (common < 0) return true;
    const int one = branch(g, a->room, common), two = branch(g, b->room, common);
    return one < 0 || two < 0 || g->rooms[one].h < 120 || g->rooms[two].h < 120;
}

// Which of what floats over the list it belongs to: a menu, the pills at the foot, or none. The list moves under them, so what
// is above or below what there is chance.
static int float_of(const Guides *g, const Thing *t) {
    for (int r = t->room; r >= 0; r = g->rooms[r].parent) {
        if (!strcmp(g->rooms[r].name, "menu") || !strcmp(g->rooms[r].name, "skin")) return 1;
        if (!strcmp(g->rooms[r].name, "footer")) return 2;
    }
    return 0;
}

static float top_of(const Thing *t) { return t->kind == THING_TEXT && !t->lines && !isnan(t->base) ? 2 * t->middle - t->base : t->t; }
static float low_of(const Thing *t) { return t->kind == THING_TEXT && !t->lines && !isnan(t->base) ? t->base : t->b; }

static bool beside(const Guides *g, const Thing *a, const Thing *b) {
    const float over = fminf(low_of(a), low_of(b)) - fmaxf(top_of(a), top_of(b)), least = fminf(low_of(a) - top_of(a), low_of(b) - top_of(b));
    return least > 0 && over >= least * 0.5f && low_of(a) - top_of(a) <= 90 && low_of(b) - top_of(b) <= 90 && same_pane(g, a, b);
}

static bool holds(const Thing *out, const Thing *in) {
    return out->kind == THING_BOX && out->x <= in->l + 0.5f && out->y <= in->t + 0.5f && out->x + out->w >= in->r - 0.5f && out->y + out->h >= in->b - 0.5f && out->w * out->h > in->w * in->h * 0.9f && out != in;
}

// A ground is what other things lie on. A small one, such as a button, a key or a line, is a thing of its own.
static bool is_line(const Thing *t) { return t->kind == THING_BOX && (t->h <= 2 || t->w <= 2); }
static bool is_ground(const Thing *t) { return t->kind == THING_BOX && !is_line(t) && (t->w > 60 || t->h > 40); }
// What stands on a small box, such as the sign on a key, goes with that.
static bool is_face(const Guides *g, const Thing *t) {
    for (int i = 0; i < g->count; i++) if (holds(&g->things[i], t) && !is_ground(&g->things[i])) return true;
    return false;
}

static void add_shared(Guides *g, Shared s) {
    if (g->shared_count == g->shared_room) g->shared = realloc(g->shared, sizeof *g->shared * (size_t)(g->shared_room = g->shared_room * 2 + 64));
    g->shared[g->shared_count++] = s;
}

static void add_miss(Guides *g, Miss m) {
    const Thing *a = &g->things[m.a], *b = &g->things[m.b];
    m.times = 1;
    // Ten rows with the same one are one finding.
    for (int i = 0; i < g->miss_count; i++) {
        Miss *o = &g->misses[i];
        if (!strcmp(o->what, m.what) && !strcmp(g->things[o->a].path, a->path) && !strcmp(g->things[o->b].path, b->path) && fabsf(o->off - m.off) < SAME) {
            o->times++;
            o->score += 1.0f / (float)o->times;
            return;
        }
    }
    for (int i = 0; k_meant[i].what && !m.why; i++) {
        // `sides` are both, so that it is also meant so in a window that is turned round.
        const bool side = !strcmp(m.what, "starts") || !strcmp(m.what, "ends");
        if (!strcmp(k_meant[i].what, "sides") ? !side : fnmatch(k_meant[i].what, m.what, 0) != 0) continue;
        const char *p = k_meant[i].a, *q = k_meant[i].b;
        if ((!fnmatch(p, a->path, 0) && !fnmatch(q, b->path, 0)) || (!fnmatch(p, b->path, 0) && !fnmatch(q, a->path, 0))) m.why = k_meant[i].why;
    }
    if (g->miss_count == g->miss_room) g->misses = realloc(g->misses, sizeof *g->misses * (size_t)(g->miss_room = g->miss_room * 2 + 32));
    g->misses[g->miss_count++] = m;
}

// How much a distance looks like a mistake: one to three points do, more and more may be meant.
static float doubt(float off) { return off < 1 ? 0.7f : off <= 3 ? 1.0f : 1.0f - (off - 3) / 6; }

// The edges of `layer` that something can stand at. An edge counts when nothing is before it in its line, or when another line
// has one at the same place. What comes after a word is wherever that ends.
typedef struct { float at; int thing; bool ground; } Edge;

static int by_place(const void *a, const void *b) {
    const Edge *p = a, *q = b;
    return p->at < q->at ? -1 : p->at > q->at ? 1 : p->thing - q->thing;
}

static float edge_at(const Thing *t, int layer) { return layer == LAYER_STARTS ? t->start : t->end; }

// Large letters leave more room beside them than small ones. Laid out at one place, or seen at one: both are in line.
static bool in_line(const Thing *a, const Thing *b, int layer) {
    const float off = edge_at(a, layer) - edge_at(b, layer), side = a->side - b->side;
    return fabsf(off) < 0.6f || fabsf(layer == LAYER_STARTS ? off - side : off + side) < SAME;
}

static bool is_free(const Guides *g, const Thing *t, int layer) {
    for (int i = 0; i < g->count; i++) {
        const Thing *o = &g->things[i];
        if (o == t || is_ground(o) || is_line(o) || holds(o, t) || holds(t, o) || !beside(g, t, o)) continue;
        if (layer == LAYER_STARTS ? o->r <= t->l + 0.5f : o->l >= t->r - 0.5f) return false;
    }
    return true;
}

// Words that begin where others above or below them do end wherever they end, and the other way round in Arabic.
static bool hangs(const Guides *g, const Thing *t, int layer) {
    if (t->kind != THING_TEXT) return false;
    const int other = layer == LAYER_STARTS ? LAYER_ENDS : LAYER_STARTS;
    bool there = false;
    for (int i = 0; i < g->count; i++) {
        const Thing *o = &g->things[i];
        if (o == t || o->centered || is_ground(o) || beside(g, t, o) || !same_pane(g, t, o)) continue;
        // The same word is as long everywhere.
        if (fabsf(edge_at(o, layer) - edge_at(t, layer)) < 0.2f && strcmp(o->text, t->text)) return false;
        there |= in_line(o, t, other);
    }
    return there;
}

static void find_edges(Guides *g, int layer) {
    Edge *edges = malloc(sizeof *edges * (size_t)(g->count + 1));
    int n = 0;
    for (int i = 0; i < g->count; i++) {
        const Thing *t = &g->things[i];
        if (t->centered || is_face(g, t)) continue;
        const float at = edge_at(t, layer);
        bool counts = is_free(g, t, layer) && !hangs(g, t, layer);
        for (int k = 0; k < g->count && !counts; k++) {
            const Thing *o = &g->things[k];
            counts = k != i && !o->centered && is_ground(o) == is_ground(t) && !beside(g, t, o) && fabsf(edge_at(o, layer) - at) < 0.2f && !strcmp(o->path, t->path) && (o->kind != THING_TEXT || strcmp(o->text, t->text));
        }
        if (counts) edges[n++] = (Edge){ at, i, is_ground(t) };
    }
    qsort(edges, (size_t)n, sizeof *edges, by_place);
    // Those at one place are one line. Grounds have lines of their own.
    for (int ground = 0; ground < 2; ground++) {
        struct { float at; int first, last, count; } lines[256];
        int count = 0;
        for (int i = 0; i < n; i++) {
            if (edges[i].ground != (ground == 1)) continue;
            if (!count || edges[i].at - lines[count - 1].at >= SAME) {
                if (count == 256) break;
                lines[count].at = edges[i].at, lines[count].first = lines[count].last = i, lines[count].count = 0;
                count++;
            }
            lines[count - 1].last = i;
            lines[count - 1].count++;
        }
        for (int i = 0; i < count; i++) {
            float from = 1e9f, to = -1e9f;
            for (int k = lines[i].first; k <= lines[i].last; k++) {
                if (edges[k].ground != (ground == 1)) continue;
                const Thing *t = &g->things[edges[k].thing];
                from = fminf(from, t->t), to = fmaxf(to, t->b);
            }
            if (lines[i].count > 1) add_shared(g, (Shared){ layer, lines[i].at, from, to, lines[i].count });
            for (int j = i + 1; j < count && lines[j].at - lines[i].at <= FAR; j++) {
                // The two that are closest to each other show it best.
                float near = 1e9f;
                int a = -1, b = -1;
                for (int k = lines[i].first; k <= lines[i].last; k++) for (int m = lines[j].first; m <= lines[j].last; m++) {
                    if (edges[k].ground != (ground == 1) || edges[m].ground != (ground == 1)) continue;
                    const Thing *p = &g->things[edges[k].thing], *q = &g->things[edges[m].thing];
                    if (holds(p, q) || holds(q, p) || beside(g, p, q) || !same_pane(g, p, q) || in_line(p, q, layer)) continue;
                    // Where words are in line at one side, they are as long as they are at the other.
                    if ((p->kind == THING_TEXT || q->kind == THING_TEXT) && in_line(p, q, layer == LAYER_STARTS ? LAYER_ENDS : LAYER_STARTS)) continue;
                    const float apart = fmaxf(p->t, q->t) - fminf(p->b, q->b);
                    if (apart < near) near = apart, a = edges[k].thing, b = edges[m].thing;
                }
                if (a < 0) continue;
                const float off = lines[j].at - lines[i].at;
                const float weight = log2f(1 + fminf((float)lines[i].count, 12)) + log2f(1 + fminf((float)lines[j].count, 12));
                add_miss(g, (Miss){ .layer = layer, .a = a, .b = b, .at = lines[i].at, .to = lines[j].at, .off = off, .score = weight * doubt(off) * (near < 60 ? 1 : 0.6f), .what = k_layers[layer] });
            }
        }
    }
    free(edges);
}

// What is centered has its middle under that of what is above it.
static void find_centers(Guides *g) {
    for (int i = 0; i < g->count; i++) {
        const Thing *a = &g->things[i];
        if (!a->centered || is_ground(a) || is_face(g, a)) continue;
        int next = -1;
        for (int k = 0; k < g->count; k++) {
            const Thing *b = &g->things[k];
            if (k == i || !b->centered || is_ground(b) || is_face(g, b) || b->t < a->b - 1 || !same_pane(g, a, b)) continue;
            if (b->l > a->r || b->r < a->l) continue;
            if (next < 0 || b->t < g->things[next].t) next = k;
        }
        if (next < 0) continue;
        const Thing *b = &g->things[next];
        // Letters are centered with the room that each has beside it.
        const float p = (a->start + a->end) / 2, q = (b->start + b->end) / 2, off = fabsf(p - q);
        if (off >= 1 && off <= FAR) add_miss(g, (Miss){ .layer = LAYER_STARTS, .a = i, .b = next, .at = p, .to = q, .off = off, .score = 2 * doubt(off), .what = "centers" });
    }
}

// Whether other words stand above or below these beside `o`: then it is the block that has a middle.
static bool stacked(const Guides *g, const Thing *t, const Thing *o) {
    if (t->lines) return true;
    for (int i = 0; i < g->count; i++) {
        const Thing *s = &g->things[i];
        if (s == t || s == o || s->kind != THING_TEXT || s->l > t->r || s->r < t->l || beside(g, s, t) || !same_pane(g, s, t)) continue;
        const float gap = fmaxf(top_of(s), top_of(t)) - fminf(low_of(s), low_of(t));
        if (gap < 16 && fminf(low_of(s), o->b) - fmaxf(top_of(s), o->t) > 2) return true;
    }
    return false;
}

static void find_rows(Guides *g) {
    for (int i = 0; i < g->count; i++) {
        const Thing *a = &g->things[i];
        if (is_ground(a) || is_line(a)) continue;
        // The next one in its line.
        int next = -1;
        for (int k = 0; k < g->count; k++) {
            const Thing *b = &g->things[k];
            if (k == i || is_ground(b) || is_line(b) || holds(a, b) || holds(b, a) || b->l < a->r - 1 || float_of(g, a) != float_of(g, b) || !beside(g, a, b)) continue;
            if (next < 0 || b->l < g->things[next].l) next = k;
        }
        if (next >= 0) {
            const Thing *b = &g->things[next];
            if (a->kind == THING_TEXT && b->kind == THING_TEXT && !a->lines && !b->lines) {
                const float off = fabsf(a->base - b->base);
                if (off < SAME) add_shared(g, (Shared){ LAYER_BASELINES, a->base, a->l, b->r, 2 });
                else if (off <= FAR) add_miss(g, (Miss){ .layer = LAYER_BASELINES, .a = i, .b = next, .at = a->base, .to = b->base, .off = off, .score = 2.4f * doubt(off), .what = "baselines" });
            } else if (!stacked(g, a, b) && !stacked(g, b, a)) {
                const float off = fabsf(a->middle - b->middle);
                // What is seen of a picture has its middle on whole or half points.
                if (off <= 1.05f) add_shared(g, (Shared){ LAYER_MIDDLES, a->middle, a->l, b->r, 2 });
                else if (off <= FAR) add_miss(g, (Miss){ .layer = LAYER_MIDDLES, .a = i, .b = next, .at = a->middle, .to = b->middle, .off = off, .score = 2.2f * doubt(off), .what = "middles" });
            }
        }
        // The box it lies on, the smallest one.
        int box = -1;
        for (int k = 0; k < g->count; k++) if (holds(&g->things[k], a) && float_of(g, &g->things[k]) == float_of(g, a) && !is_line(&g->things[k]) && (box < 0 || g->things[k].w * g->things[k].h < g->things[box].w * g->things[box].h)) box = k;
        if (box < 0 || g->things[box].h > 60) continue;
        const Thing *on = &g->things[box];
        if (!stacked(g, a, on)) {
            const float mid = on->y + on->h / 2, off = fabsf(a->middle - mid);
            if (off > 1.05f && off <= FAR) add_miss(g, (Miss){ .layer = LAYER_MIDDLES, .a = i, .b = box, .at = a->middle, .to = mid, .off = off, .score = 2.2f * doubt(off), .what = "middles" });
        }
    }
}

// What can be seen in each room, and then: the gaps between three or more that follow each other in one room, the room left on
// both sides of what lies on a box, and corners that lie in corners.
typedef struct { float l, t, r, b; int thing; } Seen;

static void widen_seen(Seen *s, const Thing *t, int i) {
    if (s->thing < 0) { *s = (Seen){ t->start, top_of(t), t->end, low_of(t), i }; return; }
    s->l = fminf(s->l, t->start), s->r = fmaxf(s->r, t->end);
    s->t = fminf(s->t, top_of(t)), s->b = fmaxf(s->b, low_of(t));
}

static void find_gaps(Guides *g) {
    Seen *seen = malloc(sizeof *seen * (size_t)(g->room_count + 1));
    for (int i = 0; i < g->room_count; i++) seen[i].thing = -1;
    for (int i = 0; i < g->count; i++) for (int r = g->things[i].room; r >= 0; r = g->rooms[r].parent) widen_seen(&seen[r], &g->things[i], i);
    int *kids = malloc(sizeof *kids * (size_t)(g->room_count + 1));
    for (int r = 0; r < g->room_count; r++) {
        int n = 0;
        for (int k = r + 1; k < g->room_count; k++) if (g->rooms[k].parent == r && seen[k].thing >= 0) kids[n++] = k;
        // Those that are counted are alike. A title and what follows it are not.
        for (int k = 0; k < n; k++) if (strcmp(g->rooms[kids[k]].name, "") && !(g->rooms[kids[k]].name[0] >= '0' && g->rooms[kids[k]].name[0] <= '9')) n = 0;
        if (n < 3 || n > 40) continue;
        for (int down = 0; down < 2; down++) {
            float gaps[40];
            bool runs = true;
            for (int k = 0; k + 1 < n && runs; k++) {
                const Seen *p = &seen[kids[k]], *q = &seen[kids[k + 1]];
                if (!down && q->l < p->l) { const Seen *swap = p; p = q; q = swap; }
                gaps[k] = down ? q->t - p->b : q->l - p->r;
                runs = gaps[k] >= -0.5f && gaps[k] < 60;
            }
            if (!runs) continue;
            for (int k = 0; k + 2 < n; k++) {
                // The width of words is rounded up to whole points.
                const float off = fabsf(gaps[k] - gaps[k + 1]);
                if (off < 1 || off > FAR) continue;
                const Seen *p = &seen[kids[k + 1]];
                add_miss(g, (Miss){ .layer = LAYER_GAPS, .a = p->thing, .b = seen[kids[k + 2]].thing, .at = down ? p->t : p->l, .to = down ? p->b : p->r, .off = off, .score = 1.6f * doubt(off), .what = down ? "gaps down" : "gaps" });
            }
        }
    }
    free(kids);
    free(seen);
    for (int i = 0; i < g->count; i++) {
        const Thing *box = &g->things[i];
        if (box->kind != THING_BOX || is_line(box)) continue;
        Seen in = { 0, 0, 0, 0, -1 };
        for (int k = 0; k < g->count; k++) if (holds(box, &g->things[k]) && float_of(g, box) == float_of(g, &g->things[k])) widen_seen(&in, &g->things[k], k);
        if (in.thing >= 0) {
            const float left = in.l - box->x, right = box->x + box->w - in.r, off = fabsf(left - right);
            if (off >= 1 && off <= FAR && left < 30 && right < 30) add_miss(g, (Miss){ .layer = LAYER_GAPS, .a = in.thing, .b = i, .at = left, .to = right, .off = off, .score = 1.8f * doubt(off), .what = "paddings" });
        }
        if (box->radius < 2) continue;
        for (int k = 0; k < g->count; k++) {
            const Thing *out = &g->things[k];
            if (!holds(out, box) || out->radius < 2 || float_of(g, out) != float_of(g, box)) continue;
            const float dx = fminf(box->x - out->x, out->x + out->w - box->x - box->w), dy = fminf(box->y - out->y, out->y + out->h - box->y - box->h);
            const float inset = fmaxf(dx, dy), want = fmaxf(0, out->radius - inset), off = fabsf(want - box->radius);
            // So far from the corner that it would be all but sharp, a box has corners of its own.
            if (fabsf(dx - dy) > 4 || inset > out->radius || want < 4 || off < 1 || off > 12) continue;
            add_miss(g, (Miss){ .layer = LAYER_ROOMS, .a = i, .b = k, .at = box->radius, .to = want, .off = off, .score = 1.5f, .what = "corners" });
        }
    }
}

static int by_score(const void *a, const void *b) {
    const Miss *p = a, *q = b;
    if (!p->why != !q->why) return p->why ? 1 : -1;
    return p->score > q->score ? -1 : p->score < q->score ? 1 : 0;
}

static void guides_find(Guides *g) {
    free(g->misses); free(g->shared);
    g->misses = NULL, g->shared = NULL;
    g->miss_count = g->miss_room = g->shared_count = g->shared_room = 0;
    find_edges(g, LAYER_STARTS);
    find_edges(g, LAYER_ENDS);
    find_centers(g);
    find_rows(g);
    find_gaps(g);
    qsort(g->misses, (size_t)g->miss_count, sizeof *g->misses, by_score);
}

// The names of the rooms around it, the outer ones left out, and # for a number, so that the same thing is called the same in each row.
static void guides_name(const Guides *g, Thing *t) {
    const char *names[4];
    int n = 0;
    for (int r = t->room; r >= 0 && n < 4; r = g->rooms[r].parent) if (g->rooms[r].name[0]) names[n++] = g->rooms[r].name;
    size_t at = 0;
    t->path[0] = 0;
    while (n--) {
        const bool number = names[n][0] >= '0' && names[n][0] <= '9';
        const int wrote = snprintf(t->path + at, sizeof t->path - at, "%s%s", at ? "/" : "", number ? "#" : names[n]);
        if (wrote < 0 || (at += (size_t)wrote) >= sizeof t->path) break;
    }
}

static void guides_line(const Guides *g, const Miss *m, char *out, size_t room) {
    const Thing *a = &g->things[m->a], *b = &g->things[m->b];
    char many[24] = "";
    if (m->times > 1) snprintf(many, sizeof many, " x%d", m->times);
    snprintf(out, room, "%4.1f  %-10s %4.1f pt%s  %s%s%s%s (%.1f)  |  %s%s%s%s (%.1f)", m->score, m->what, m->off, many,
        a->path, a->text[0] ? " \"" : "", a->text, a->text[0] ? "\"" : "", m->at, b->path, b->text[0] ? " \"" : "", b->text, b->text[0] ? "\"" : "", m->to);
}
