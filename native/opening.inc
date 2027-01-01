// The opening that is shown once, before the setup: a drop falls, becomes the bolt, the bolt becomes the search, and that
// tries itself out. native/mac/opening.m and native/linux/opening.c have the window, the pictures of the words and the
// graphics driver. What happens, and how it looks, is all here, and the same on both.
//
// Its points count from the middle of the film, which is at MID_X, MID_Y. The window that it ends in may be elsewhere, and
// then the glass goes there as it becomes that.
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "bits.inc"

#define MID_X 720.0f
#define MID_Y 450.0f
// The liquid is a field of cells, each of CELL points. The top row is at the top of the screen.
#define FIELD_W 720
#define FIELD_H 450
#define CELL 2.0f

#define BAR_W 560.0f
#define BAR_H 56.0f
#define FULL_W 760.0f
#define FULL_H 500.0f

// When what happens, in seconds.
#define BORN 0.50f   // the drop comes out of the edge
#define LETS_GO 2.35f
#define FLOWS 3.55f  // it becomes the bolt
#define NAMED 4.95f
#define MELTS 7.25f
#define OPENS 7.55f  // it becomes the search
#define ASKS 8.80f   // that is typed into

// --- What is tried out

#define MOST_ASKED 4
#define MOST_SHOWN 8
#define MOST_LETTERS 32
#define MOST_ROWS 3

#define MOST_TICKS 3

typedef struct { uint64_t kind; float pt; uint32_t ink; char *title, *word, *icon; } OpeningRow;

// What the end of a timer's row says some seconds after it came: from when on, and from where to where on the paper that
// is something else than at first.
typedef struct { char *says; float at, from, to; } OpeningTick;

// One list of results.
typedef struct {
    char *label;       // above it
    char *asked;       // for an answer: the small line over it
    OpeningRow rows[MOST_ROWS];
    int row_count;
    char *emoji;       // or lines of these, with spaces between them
    int emoji_count;
    OpeningTick ticks[MOST_TICKS]; // for a timer that runs, one for each second
    int tick_count;
    int asked_by;
    float at, h;       // when it comes, and how high the glass is around it
} OpeningList;

typedef struct {
    char *text;
    float at, end;
    int letters;
    bool back;  // it runs from the left in a search that runs from the right
    float x[MOST_LETTERS + 1]; // how wide its first letters are
} OpeningAsk;

// One of the pictures of words, in a tall one that holds them all.
typedef struct { float y, h; } OpeningPart;

typedef struct {
    char *all, *name, *hint;
    OpeningAsk asks[MOST_ASKED];
    OpeningList lists[MOST_SHOWN];
    int ask_count, list_count;
    bool light, right; // `right`: everything stands where a mirror would show it, and the words don't
    bool cut;           // somebody has seen enough
    float grows, ends;  // when the search becomes the whole window, and when it is that
    float to_x, to_y;   // how far from here that window is
    float at_x, at_y;   // and how far the glass has come
    float screen_w, screen_h, left, top; // in points, and where its corner is
    // The bits: where they belong, where they are, and how fast they go.
    float *bolt_x, *bolt_y, *drop_x, *drop_y, *x, *y, *vx, *vy;
    float *cells[6];
    uint16_t *field;    // for the graphics driver: how full a cell is, how high the liquid stands there, its shadow, and nothing
    int x0, x1, y0, y1; // the cells that have any
    bool there;         // the field has something in it
    float drop, drop_v, stretch, stretch_v, landed;
    float t, neck_from;
    float w, h, radius, zoom, seen, shade, lens; // the glass
    float lit[5], lit_v[5]; // the light on the chosen row: its top, height, left, roundness and width
    OpeningPart name_part, lead_part, hint_part, ask_parts[MOST_ASKED], list_parts[MOST_SHOWN];
    float paper_w, paper_h, paper_scale;
} Opening;

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float between(float a, float b, float t) { return a + (b - a) * t; }
// From 0 to 1, starting and ending without a jump, and `ease` without a jolt either.
static float soft(float a, float b, float v) { v = clampf((v - a) / (b - a), 0, 1); return v * v * (3 - 2 * v); }
static float ease(float a, float b, float v) { v = clampf((v - a) / (b - a), 0, 1); return v * v * v * (v * (v * 6 - 15) + 10); }
static float turns(float seconds) { return 6.2831853f / seconds; }

// Where a spring from 0 to 1 is after `t`. Its `bounce` is 0 for none.
static float sprung(float t, float seconds, float bounce) {
    if (t <= 0) return 0;
    float w = turns(seconds), z = 1 - bounce;
    if (z > 0.999f) return 1 - expf(-w * t) * (1 + w * t);
    float q = w * sqrtf(1 - z * z);
    return 1 - expf(-z * w * t) * (cosf(q * t) + z * w / q * sinf(q * t));
}

// --- What is said

static char *next_field(char **from, char stop) {
    char *s = *from, *end = s ? strchr(s, stop) : NULL;
    if (!s) return NULL;
    if (end) *end = 0;
    *from = end ? end + 1 : NULL;
    return s;
}

// Reads what opening.blood wrote: a line for each thing, with tabs between its parts.
static bool opening_read(Opening *o, const uint8_t *text, size_t len) {
    o->all = calloc(len + 1, 1);
    if (!o->all) return false;
    memcpy(o->all, text, len);
    char *rest = o->all, *line;
    OpeningList *list = NULL;
    while ((line = next_field(&rest, '\n'))) {
        char *parts[7] = {};
        for (int i = 0; i < 7 && line; i++) parts[i] = next_field(&line, '\t');
        for (int i = 0; i < 7; i++) if (!parts[i]) parts[i] = o->all + len;
        const char *is = parts[0];
        if (!strcmp(is, "name")) o->name = parts[1];
        else if (!strcmp(is, "hint")) o->hint = parts[1];
        else if (!strcmp(is, "right")) o->right = true;
        else if (!strcmp(is, "ask") && o->ask_count < MOST_ASKED) o->asks[o->ask_count++].text = parts[1];
        else if (!strcmp(is, "list") && o->ask_count && o->list_count < MOST_SHOWN) {
            list = &o->lists[o->list_count++];
            *list = (OpeningList){ .label = parts[1], .asked = parts[2], .asked_by = o->ask_count - 1 };
        } else if (!strcmp(is, "row") && list && list->row_count < MOST_ROWS) {
            list->rows[list->row_count++] = (OpeningRow){ strtoull(parts[1], NULL, 10), strtof(parts[2], NULL), (uint32_t)strtoul(parts[3], NULL, 10), parts[4], parts[5], parts[6] };
        } else if (!strcmp(is, "tick") && list && list->row_count == 1 && list->tick_count < MOST_TICKS && *parts[1]) list->ticks[list->tick_count++].says = parts[1];
        else if (!strcmp(is, "emoji") && list) {
            list->emoji = parts[1];
            list->emoji_count = 1;
            for (const char *c = parts[1]; *c; c++) list->emoji_count += *c == ' ';
            if (list->emoji_count > 16) list->emoji_count = 16;
        }
    }
    return o->name && o->hint;
}

#define ROWS_AT 84.0f
#define ROW 38.0f
#define ROW_FACE 34.0f
#define ANSWER_FACE 72.0f
#define TILE 58.0f
#define TILE_FACE 54.0f
#define EDGE 10.0f
// All that can be seen begins this far from the left of the glass, and ends as far from its right: icons, labels, emoji,
// words, and the round button.
#define INSET 24.0f
// The light on a row lies 6 points around an icon.
#define LIT_AT (INSET - 6)
// Where the words beside an icon begin.
#define WORDS_AT 54.0f
// As wide as this, and its middle where the shader has it, at 524.
#define BUTTON 24.0f
// How wide an emoji is, and from where to where the eight in a line are.
#define EMOJI 30.0f
#define TILES_AT (INSET + EMOJI / 2 - TILE_FACE / 2)
#define TILE_STEP ((BAR_W - 2 * INSET - EMOJI) / 7)

static bool is_answer(const OpeningList *l) { return l->asked && *l->asked; }

static float list_height(const OpeningList *l) {
    if (l->emoji) return ROWS_AT + (float)((l->emoji_count + 7) / 8) * TILE - (TILE - TILE_FACE) + EDGE;
    if (is_answer(l)) return ROWS_AT + ANSWER_FACE + EDGE;
    return ROWS_AT + (float)l->row_count * ROW - (ROW - ROW_FACE) + EDGE;
}

// How long a timer runs before something else is typed. It goes on until its list is gone.
#define TIMED 2.5f

// When everything is typed and shown. A letter takes its time, and nobody types like a clock.
static float typed_at(int letter) { return 0.071f * (float)letter + 0.018f * sinf((float)letter * 2.3f); }

static void opening_plan(Opening *o) {
    float at = ASKS;
    for (int a = 0, n = 0; a < o->ask_count; a++) {
        OpeningAsk *ask = &o->asks[a];
        ask->at = at;
        at += typed_at(ask->letters) + 0.06f;
        bool first = true;
        for (; n < o->list_count && o->lists[n].asked_by == a; n++, first = false) {
            OpeningList *l = &o->lists[n];
            at += first ? 0 : 0.62f;
            l->at = at;
            l->h = list_height(l);
            // Seconds as long as any other.
            for (int i = 0; i < l->tick_count; i++) l->ticks[i].at = at + (float)(i + 1);
        }
        // What takes longer to read stays longer.
        at += n && o->lists[n - 1].tick_count ? TIMED : n && (is_answer(&o->lists[n - 1]) || o->lists[n - 1].emoji) ? 1.65f : 1.25f;
        ask->end = a + 1 < o->ask_count ? at - 0.14f : 1e9f;
    }
    o->grows = at;
    // Not hypotf, which would need glibc 2.35 on Linux.
    o->ends = at + 1.05f + 0.25f * clampf(sqrtf(o->to_x * o->to_x + o->to_y * o->to_y) / 600, 0, 1);
}

// --- The pictures of the words

// What the two systems draw words and icons with: into straight RGBA `paper`, of `o->paper_w` by `o->paper_h` pixels,
// `paper_scale` to a point. Words start at `x`, or end there for a `side` of 1, or have their middle there for 2. `face` is
// one of Blood's, and `a` how solid they are.
typedef struct Paper Paper;
static float paper_words(Paper *p, const char *text, float x, float baseline, float pt, int face, float a, int side, float room);
static void paper_icon(Paper *p, uint64_t kind, const char *name, float pt, uint32_t ink, float x, float y, float box);
static float words_width(const char *text, size_t len, float pt, int face);
// Its pixels, with all that was drawn so far.
static uint8_t *paper_pixels(Paper *p);

enum { FACE_PLAIN = 0, FACE_MIDDLE = 1, FACE_STRONG = 2 };

#define NAME_PT 64.0f
#define NAME_H 100.0f

// How long the start of a text is that has `n` letters.
static size_t letters_long(const char *text, int n) {
    size_t i = 0;
    while (text[i] && n > 0) for (n--, i++; ((uint8_t)text[i] & 0xC0) == 0x80;) i++;
    return i;
}

// Whether its first letter is one of those that run from the right.
static bool from_right(const char *text) {
    for (; *text; text++) {
        uint8_t c = (uint8_t)*text;
        if (c >= 0xD6 && c <= 0xDB) return true;
        if (c >= 0xC3 || (c | 32) - 'a' < 26u) return false;
    }
    return false;
}

#define WORD_PT 12
#define WORD_ROOM 200
// Left of the button.
#define WORD_ENDS (INSET + BUTTON + 13)

// Finds the digits that a tick changes. Only they are taken from the second picture, so that nothing beside them moves,
// however wide a digit is in the font.
static void find_tick(const Opening *o, const OpeningList *l, OpeningTick *k) {
    const char *was = l->rows[0].word, *now = k->says;
    const size_t a = strlen(was), b = strlen(now);
    size_t p = 0, s = 0;
    while (p < a && p < b && was[p] == now[p]) p++;
    while (p && (((uint8_t)was[p] & 0xC0) == 0x80 || ((uint8_t)now[p] & 0xC0) == 0x80)) p--;
    while (s < a - p && s < b - p && was[a - 1 - s] == now[b - 1 - s]) s++;
    while (s && ((uint8_t)was[a - s] & 0xC0) == 0x80) s--;
    const float all = words_width(was, a, WORD_PT, FACE_PLAIN), changes = words_width(was + p, a - s - p, WORD_PT, FACE_PLAIN);
    const float wide = fmaxf(changes, words_width(now + p, b - s - p, WORD_PT, FACE_PLAIN));
    float before = words_width(was, p, WORD_PT, FACE_PLAIN);
    if (from_right(was)) {
        // The words run from the right, and the time in them from the left.
        size_t time = p;
        while (time && was[time - 1] >= '0' && was[time - 1] <= ':') time--;
        before = words_width(was + a - s, s, WORD_PT, FACE_PLAIN) + words_width(was + time, p - time, WORD_PT, FACE_PLAIN);
    }
    if (all > WORD_ROOM) k->from = o->right ? WORD_ENDS : BAR_W - WORD_ENDS - WORD_ROOM, k->to = k->from + WORD_ROOM;
    else if (o->right) k->from = WORD_ENDS + before, k->to = k->from + wide;
    else k->to = BAR_W - WORD_ENDS - (all - before - changes), k->from = k->to - wide;
}

// Finds the place of each picture, and the size of the paper.
static void opening_lay_out(Opening *o) {
    float y = 0;
#define PART(p, tall) (p) = (OpeningPart){ y, tall }, y += (tall) + 4
    PART(o->name_part, NAME_H);
    PART(o->lead_part, BAR_H);
    PART(o->hint_part, BAR_H);
    for (int i = 0; i < o->ask_count; i++) PART(o->ask_parts[i], BAR_H);
    // From under the field to the last row.
    for (int i = 0; i < o->list_count; i++) {
        PART(o->list_parts[i], list_height(&o->lists[i]) - BAR_H);
        // Right under it, as the shader knows, all of it again with each other time.
        for (int k = 0; k < o->lists[i].tick_count; k++) y += o->list_parts[i].h + 4, find_tick(o, &o->lists[i], &o->lists[i].ticks[k]);
    }
#undef PART
    o->paper_w = BAR_W;
    o->paper_h = y;
    for (int i = 0; i < o->ask_count; i++) {
        OpeningAsk *a = &o->asks[i];
        a->back = o->right && !from_right(a->text);
        while (a->letters < MOST_LETTERS && a->text[letters_long(a->text, a->letters)]) a->letters++;
        for (int n = 0; n <= MOST_LETTERS; n++) a->x[n] = words_width(a->text, letters_long(a->text, n < a->letters ? n : a->letters), 20, FACE_PLAIN);
    }
}

// Words and icons where they stand on the paper. The shader looks at that from the other side when all runs from the right.
static float put_words(const Opening *o, Paper *p, const char *text, float x, float baseline, float pt, int face, float a, int side, float room) {
    return paper_words(p, text, o->right ? BAR_W - x : x, baseline, pt, face, a, o->right && side < 2 ? 1 - side : side, room);
}

static void put_icon(const Opening *o, Paper *p, uint64_t kind, const char *name, float pt, uint32_t ink, float x, float y, float box) {
    paper_icon(p, kind, name, pt, ink, o->right ? BAR_W - x : x, y, box);
}

// Moves what was drawn between `top` and `bottom`, up to `wide` from the edge, so that what can be seen of it begins at
// INSET. Icons and letters have room of their own around them, each another.
static void line_up(const Opening *o, Paper *p, float top, float bottom, float wide) {
    uint8_t *all = paper_pixels(p);
    const float s = o->paper_scale;
    const long w = (long)ceilf(o->paper_w * s), high = (long)ceilf(o->paper_h * s), n = lroundf(wide * s), left = o->right ? w - n : 0;
    const long y0 = lroundf(fmaxf(top, 0) * s), y1 = lroundf(bottom * s) < high ? lroundf(bottom * s) : high;
    long first = n;
#define SOLID(i) all[(y * w + (o->right ? w - 1 - (i) : (i))) * 4 + 3]
    // A pixel at the edge that is less than half as solid as the rest does not count.
    int most = 0;
    for (long y = y0; y < y1; y++) for (long i = 0; i < n; i++) if (SOLID(i) > most) most = SOLID(i);
    for (long y = y0; y < y1; y++) for (long i = 0; i < first; i++) if (SOLID(i) * 2 > most) first = i;
#undef SOLID
    const long by = lroundf(INSET * s) - first, far = by < 0 ? -by : by;
    if (first == n || !by || far >= n) return;
    // To the right, or where all is mirrored to the left.
    const bool on = (by > 0) != o->right;
    for (long y = y0; y < y1; y++) {
        uint8_t *line = all + (y * w + left) * 4;
        memmove(line + (on ? far * 4 : 0), line + (on ? 0 : far * 4), (size_t)(n - far) * 4);
        memset(line + (on ? 0 : (n - far) * 4), 0, (size_t)far * 4);
    }
}

static void opening_draw_list(const Opening *o, Paper *p, const OpeningList *l, float y) {
    const float strong = o->light ? 0.92f : 1, quiet = o->light ? 0.52f : 0.46f;
    y -= BAR_H;
    put_words(o, p, l->label, INSET, y + 76, 11, FACE_STRONG, quiet, 0, 300);
    line_up(o, p, y + 62, y + 82, 340);
    if (l->emoji) {
        char *all = strdup(l->emoji), *rest = all, *one;
        for (int i = 0; all && i < l->emoji_count && (one = next_field(&rest, ' ')); i++)
            put_icon(o, p, 2, one, 30, 0, TILES_AT + (float)(i % 8) * TILE_STEP + TILE_FACE / 2, y + ROWS_AT + (float)(i / 8) * TILE + TILE_FACE / 2, 36);
        free(all);
        // All that stand first in a line, and nothing of those beside them.
        line_up(o, p, y + ROWS_AT, y + l->h, TILES_AT + TILE_FACE);
        return;
    }
    for (int i = 0; i < l->row_count; i++) {
        const OpeningRow *r = &l->rows[i];
        bool tall = is_answer(l);
        float mid = y + ROWS_AT + (float)i * ROW + (tall ? ANSWER_FACE : ROW_FACE) / 2;
        // A sign on a tile is in its middle already, see tile.inc, and the tile is 22 wide.
        const bool tile = r->kind & 4;
        put_icon(o, p, r->kind, r->icon, r->pt, r->ink, tile ? INSET + 11 : 32, mid, 28);
        if (!tile) line_up(o, p, mid - 16, mid + 16, WORDS_AT - 1);
        float word = put_words(o, p, r->word, BAR_W - (i ? INSET : WORD_ENDS), mid + 4.3f, WORD_PT, FACE_PLAIN, quiet, 1, WORD_ROOM);
        float room = BAR_W - WORDS_AT - WORD_ENDS - word - 16;
        if (tall) {
            put_words(o, p, l->asked, WORDS_AT, y + ROWS_AT + 25, 12, FACE_PLAIN, o->light ? 0.60f : 0.55f, 0, room);
            put_words(o, p, r->title, WORDS_AT, y + ROWS_AT + 58, 28, FACE_STRONG, strong, 0, room);
        } else put_words(o, p, r->title, WORDS_AT, mid + 4.6f, 13, FACE_MIDDLE, i ? (o->light ? 0.85f : 0.88f) : strong, 0, room);
        if (!i) put_icon(o, p, 1, "more", 16, o->light ? 0x3A3A3E : 0xDCD9DA, BAR_W - INSET - BUTTON / 2, mid, 20);
    }
}

static void opening_draw_words(const Opening *o, Paper *p) {
    put_words(o, p, o->name, BAR_W / 2, o->name_part.y + 72, NAME_PT, FACE_STRONG, 1, 2, BAR_W - 40);
    put_icon(o, p, 1, "search", 20, o->light ? 0x55555A : 0xB0B0B5, 32, o->lead_part.y + 28, 24);
    line_up(o, p, o->lead_part.y + 14, o->lead_part.y + 42, WORDS_AT - 1);
    put_words(o, p, o->hint, WORDS_AT, o->hint_part.y + 35.4f, 20, FACE_PLAIN, o->light ? 0.38f : 0.42f, 0, BAR_W - WORDS_AT - INSET);
    for (int i = 0; i < o->ask_count; i++) put_words(o, p, o->asks[i].text, WORDS_AT, o->ask_parts[i].y + 35.4f, 20, FACE_PLAIN, o->light ? 0.92f : 1, 0, BAR_W - WORDS_AT - INSET);
    for (int i = 0; i < o->list_count; i++) {
        OpeningList l = o->lists[i];
        opening_draw_list(o, p, &l, o->list_parts[i].y);
        for (int k = 0; k < l.tick_count; k++) {
            l.rows[0].word = l.ticks[k].says;
            opening_draw_list(o, p, &l, o->list_parts[i].y + (float)(k + 1) * (o->list_parts[i].h + 4));
        }
    }
}

// --- The liquid

static void opening_free(Opening *o) {
    if (!o) return;
    free(o->all);
    free(o->bolt_x);
    free(o->cells[0]);
    free(o->field);
    free(o);
}

// A stage of `w` by `h` points, on which the film has its middle at `mid_x` and `mid_y`, and the window `to_x` and `to_y`
// from there.
static Opening *opening_new(const uint8_t *text, size_t len, bool light, float w, float h, float mid_x, float mid_y, float to_x, float to_y) {
    Opening *o = calloc(1, sizeof *o);
    if (!o || !opening_read(o, text, len)) return opening_free(o), NULL;
    o->light = light;
    o->screen_w = w;
    o->screen_h = h;
    o->left = MID_X - mid_x;
    o->top = MID_Y - mid_y;
    o->to_x = to_x;
    o->to_y = to_y;
    float *bits = calloc(BITS * 8, sizeof *bits), *cells = calloc(FIELD_W * FIELD_H * 6, sizeof *cells);
    o->bolt_x = bits;
    o->cells[0] = cells;
    o->field = calloc(FIELD_W * FIELD_H * 4, sizeof *o->field);
    if (!bits || !cells || !o->field) return opening_free(o), NULL;
    float **each[] = { &o->bolt_x, &o->bolt_y, &o->drop_x, &o->drop_y, &o->x, &o->y, &o->vx, &o->vy };
    for (int i = 0; i < 8; i++) *each[i] = bits + i * BITS;
    for (int i = 1; i < 6; i++) o->cells[i] = cells + i * FIELD_W * FIELD_H;
    static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint8_t value[128] = {};
    for (int i = 0; i < 64; i++) value[(int)letters[i]] = (uint8_t)i;
    for (int i = 0; i < BITS; i++) for (int k = 0; k < 4; k++) {
        const char *c = k_bits + i * 8 + k * 2;
        (*each[k])[i] = (float)(value[(int)c[0]] << 6 | value[(int)c[1]]) * 320.0f / 4095.0f - 160.0f;
    }
    o->drop = o->top - 170;
    o->drop_v = 120;
    o->landed = -1;
    for (int i = 0; i < BITS; i++) {
        o->x[i] = MID_X + o->drop_x[i];
        o->y[i] = o->drop + o->drop_y[i];
    }
    opening_lay_out(o);
    opening_plan(o);
    return o;
}

// The falling drop as a whole: where it is, and how long it is drawn out.
static void move_drop(Opening *o, float dt) {
    float t = o->t, w = turns(0.34f), want;
    if (t < BORN) return;
    if (t < LETS_GO) {
        float was = o->drop;
        o->drop = o->top - 112 + 212 * ease(BORN, BORN + 1.55f, t) + 16 * ease(LETS_GO - 0.55f, LETS_GO + 0.25f, t) + 2 * sinf((t - BORN) * 4.2f) * soft(1.5f, 1.9f, t);
        o->drop_v = (o->drop - was) / dt;
        o->stretch += (0.10f + 0.22f * ease(LETS_GO - 0.6f, LETS_GO, t) - o->stretch) * dt * 8;
        return;
    }
    float pull = 2700;
    if (o->landed < 0) {
        if (o->drop > MID_Y - 1) o->landed = t;
        want = fmaxf(0.32f * (1 - (t - LETS_GO) / 0.3f), 0.62f * clampf(o->drop_v / 1500, 0, 1.1f));
    } else {
        // It is caught where it belongs, and gets flat while that slows it down.
        float k = turns(0.62f);
        pull = -k * k * (o->drop - MID_Y) - 2 * 0.62f * k * o->drop_v;
        want = pull < 0 ? -clampf(-pull * 3.0e-5f, 0, 0.36f) : clampf(pull * 3.0e-5f * 0.55f, -0.34f, 0.34f);
    }
    o->drop_v += pull * dt;
    o->drop += o->drop_v * dt;
    o->stretch_v += (-w * w * (o->stretch - want) - 2 * 0.42f * w * o->stretch_v) * dt;
    o->stretch += o->stretch_v * dt;
}

// Every bit is on a spring of its own to where it belongs now: in the drop, in the bolt, or in the drop again that opens.
static void move_bits(Opening *o, float dt) {
    float t = o->t;
    float named = ease(NAMED - 0.12f, NAMED + 0.62f, t) * (1 - ease(MELTS - 0.22f, MELTS + 0.24f, t));
    float mid = o->drop - 66 * named, size = 1 - 0.25f * named, grown = between(0.30f, 1, ease(BORN, BORN + 1.50f, t));
    float gather = between(1, 0.80f, ease(MELTS, OPENS + 0.1f, t));
    float wide = 1 + 2.6f * ease(OPENS - 0.10f, OPENS + 0.34f, t), flat = 1 - 0.80f * ease(OPENS - 0.22f, OPENS + 0.14f, t);
    float point = o->landed >= 0 ? 0.9f * expf(-(t - o->landed) / 0.07f) : t < LETS_GO ? between(0.35f, 0.95f, ease(LETS_GO - 0.7f, LETS_GO, t))
        : fmaxf(clampf(o->stretch / 0.6f, 0, 1), 0.95f - (t - LETS_GO) * 1.2f);
    point *= 0.80f;
    const float tall = 1 + o->stretch, slim = 1 / tall, stiff = turns(0.10f);
    for (int i = 0; i < BITS; i++) {
        float dx = o->drop_x[i], dy = o->drop_y[i], bx = o->bolt_x[i], by = o->bolt_y[i], w = stiff, z = 1;
        float up = clampf(0.5f - dy / DROP_R * 0.5f, 0, 1), narrow = point * up * up * up;
        float x = dx * slim * grown * (1 - narrow), y = (dy * tall - narrow * 0.62f * DROP_R) * grown;
        if (t > FLOWS - 0.01f) {
            // What is close to the middle goes first.
            float far = clampf(sqrtf(bx * bx + by * by) / 155, 0, 1), late = 0.096f * far, s = ease(FLOWS + late, FLOWS + late + 0.46f, t);
            float breath = size * (1 + 0.007f * sinf((t - FLOWS) * 3.1f)), sway = 2.2f * sinf(by * 0.014f - (t - FLOWS) * 3.4f) * ease(FLOWS + 0.3f, FLOWS + 0.9f, t);
            x = between(x, bx * breath + sway, s);
            y = between(y, by * breath, s);
            w = between(w, turns(0.62f), ease(FLOWS, FLOWS + 0.22f, t));
            z = between(z, 0.60f, s);
            if (t > MELTS - 0.01f) {
                late = 0.10f * (1 - far);
                s = ease(MELTS + late, MELTS + late + 0.34f, t);
                x = between(x, dx * gather * size * wide, s);
                y = between(y, dy * gather * size * flat, s);
                w = between(w, turns(0.36f), s);
                z = between(z, 0.86f, s);
            }
        }
        o->vx[i] += (w * w * (MID_X + x - o->x[i]) - 2 * z * w * o->vx[i]) * dt;
        o->vy[i] += (w * w * (mid + y - o->y[i]) - 2 * z * w * o->vy[i]) * dt;
        o->x[i] += o->vx[i] * dt;
        o->y[i] += o->vy[i] * dt;
    }
}

// Spreads `a`, by `sigma` cells, where there is anything.
static void spread(const Opening *o, float *a, float *turned, float sigma) {
    int r = (int)ceilf(sigma * 2.6f);
    float k[40], sum = 0;
    if (r > 39) r = 39;
    for (int i = 0; i <= r; i++) sum += (k[i] = expf((float)(-i * i) / (2 * sigma * sigma))) * (i ? 2 : 1);
    for (int i = 0; i <= r; i++) k[i] /= sum;
    int x0 = o->x0 < r ? r : o->x0, x1 = o->x1 > FIELD_W - 1 - r ? FIELD_W - 1 - r : o->x1;
    for (int y = o->y0; y <= o->y1; y++) {
        const float *from = a + y * FIELD_W;
        float *to = turned + y * FIELD_W;
        for (int x = o->x0; x <= o->x1; x++) to[x] = k[0] * from[x];
        for (int i = 1; i <= r; i++) for (int x = x0; x <= x1; x++) to[x] += k[i] * (from[x - i] + from[x + i]);
    }
    for (int y = o->y0; y <= o->y1; y++) {
        const float *from = turned + y * FIELD_W;
        float *to = a + y * FIELD_W;
        for (int x = o->x0; x <= o->x1; x++) to[x] = k[0] * from[x];
        for (int i = 1; i <= r; i++) {
            // The liquid comes out of the top edge, and goes on behind it.
            const float *above = turned + (y - i < o->y0 ? o->y0 : y - i) * FIELD_W, *below = turned + (y + i > o->y1 ? o->y1 : y + i) * FIELD_W;
            for (int x = o->x0; x <= o->x1; x++) to[x] += k[i] * (above[x] + below[x]);
        }
    }
}

static float box_distance(float x, float y, float w, float h, float r) {
    float a = fabsf(x) - w / 2 + r, b = fabsf(y) - h / 2 + r, p = fmaxf(a, 0), q = fmaxf(b, 0);
    return sqrtf(p * p + q * q) + fminf(fmaxf(a, b), 0) - r;
}

static uint16_t half(float v) {
    union { float f; uint32_t u; } a = { v };
    int32_t e = (int32_t)(a.u >> 23 & 255) - 112;
    return e <= 0 ? 0 : e > 30 ? 0x7BFF : (uint16_t)((uint32_t)e << 10 | (a.u >> 13 & 0x3FF));
}

// How the thread looks that the drop hangs by, at `y` points from the top.
static float neck_at(const Opening *o, float y) {
    float t = o->t, there = ease(BORN - 0.25f, BORN + 0.8f, t) * (1 - ease(LETS_GO - 0.05f, LETS_GO + 0.42f, t));
    float thin = between(40, 2.5f, ease(BORN + 1.1f, LETS_GO + 0.04f, t)) * there;
    float end = t < LETS_GO ? o->drop - o->top - 40 : between(o->neck_from, 0, ease(0, 0.30f, t - LETS_GO));
    float dome = 46 * ease(BORN - 0.25f, BORN + 0.75f, t);
    float round = dome > 1 && y < dome ? sqrtf(1 - y * y / (dome * dome)) * between(30, 62, there) : 0;
    round *= 1 - ease(LETS_GO - 0.4f, LETS_GO - 0.05f, t);
    float w = 46 * there * ease(BORN + 0.75f, BORN + 1.35f, t) * expf(-y / (10 + 24 * there)) + (y < end ? thin * clampf((end - y) / 18, 0, 1) : 0) - 6 * (1 - there);
    return fmaxf(w, round);
}

// What the bits, the thread and the glass that opens are together: one skin, and how high the liquid stands under it.
static void make_field(Opening *o) {
    float *full = o->cells[0], *high = o->cells[1], *turned = o->cells[2], *shadow = o->cells[3], *inside = o->cells[4], t = o->t;
    const int all = FIELD_W * FIELD_H;
    bool pane = t > OPENS, neck = t < LETS_GO + 0.5f;
    o->there = t > BORN - 0.3f && t < OPENS + 0.9f;
    if (!o->there) return;
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (int i = 0; i < BITS; i++) {
        x0 = fminf(x0, o->x[i]), x1 = fmaxf(x1, o->x[i]);
        y0 = fminf(y0, o->y[i]), y1 = fmaxf(y1, o->y[i]);
    }
    if (neck) y0 = o->top, y1 = fmaxf(y1, o->top + 240), x0 = fminf(x0, 600), x1 = fmaxf(x1, 840);
    if (pane) {
        x0 = fminf(x0, MID_X - o->w * o->zoom / 2), x1 = fmaxf(x1, MID_X + o->w * o->zoom / 2);
        y0 = fminf(y0, MID_Y - o->h * o->zoom / 2), y1 = fmaxf(y1, MID_Y + o->h * o->zoom / 2);
    }
    // With room for its shadow.
    o->x0 = (int)clampf(x0 / CELL - 32, 0, FIELD_W - 1), o->x1 = (int)clampf(x1 / CELL + 32, 0, FIELD_W - 1);
    o->y0 = (int)clampf((y0 - o->top) / CELL - 32, 0, FIELD_H - 1), o->y1 = (int)clampf((y1 - o->top) / CELL + 32, 0, FIELD_H - 1);
    memset(full, 0, (size_t)all * sizeof *full);
    const float each = BIT_GAP * BIT_GAP * 0.8660254f / (CELL * CELL);
    for (int i = 0; i < BITS; i++) {
        float x = o->x[i] / CELL - 0.5f, y = (o->y[i] - o->top) / CELL - 0.5f, a = floorf(x), b = floorf(y), f = x - a, g = y - b;
        if (!(a >= 0 && b >= 0 && a < FIELD_W - 1 && b < FIELD_H - 1)) continue;
        float *c = full + (int)b * FIELD_W + (int)a;
        c[0] += each * (1 - f) * (1 - g);
        c[1] += each * f * (1 - g);
        c[FIELD_W] += each * (1 - f) * g;
        c[FIELD_W + 1] += each * f * g;
    }
    // While it changes its shape the skin pulls tighter, so that nothing tears.
    float in = t - FLOWS, out = t - MELTS;
    spread(o, full, turned, 1.9f + 4.6f * ease(0, 0.20f, in) * (1 - ease(0.22f, 0.72f, in)) + 4.6f * ease(0, 0.16f, out) * (1 - ease(0.26f, 0.60f, out)));
    float join = neck ? 3.2f : pane ? 6.5f * ease(0, 0.05f, t - OPENS) * (1 - ease(0.10f, 0.40f, t - OPENS)) : 0, grown = neck ? 0 : join * join / 18;
    for (int y = o->y0; y <= o->y1; y++) {
        float *row = full + y * FIELD_W, py = ((float)y + 0.5f) * CELL, thread = neck ? neck_at(o, py) : 0;
        for (int x = o->x0; x <= o->x1; x++) {
            float v = fminf(row[x], 1), px = ((float)x + 0.5f) * CELL;
            if (pane) v = fmaxf(v, clampf(0.5f - (box_distance(px - MID_X, py + o->top - MID_Y, o->w * o->zoom, o->h * o->zoom, o->radius * o->zoom) - grown) / 5, 0, 1));
            // Its soft edge would leave a line where it has no width.
            if (neck) v = fmaxf(v, clampf(0.5f + (thread - fabsf(px - MID_X)) / 5, 0, 1) * clampf(thread / 2.5f, 0, 1));
            row[x] = v;
        }
    }
    if (join > 0.3f) spread(o, full, turned, join);
    for (int y = o->y0; y <= o->y1; y++) for (int i = y * FIELD_W + o->x0; i <= y * FIELD_W + o->x1; i++) inside[i] = soft(0.22f, 0.62f, full[i]);
    // Liquid stands as high as a skin that is held at its edge and pushed from below. It is nearly that already, from the
    // picture before.
    const float damp = pane ? 0.0016f * soft(0, 0.3f, t - OPENS) * CELL * CELL : 0;
    for (int n = 0; n < 2 * (pane ? 40 : 44); n++) {
        for (int y = o->y0 + (o->y0 == 0); y < o->y1; y++) {
            float *u = high + y * FIELD_W;
            const float *in_row = inside + y * FIELD_W;
            for (int x = o->x0 + 1 + ((o->x0 + y + n) & 1); x < o->x1; x += 2) {
                float v = (u[x - 1] + u[x + 1] + u[x - FIELD_W] + u[x + FIELD_W] + in_row[x] * CELL * CELL) / (4 + damp + (1 - in_row[x]) * 3);
                v = u[x] + 1.72f * (v - u[x]);
                u[x] = v > 0 ? v : 0;
            }
        }
        if (o->y0 == 0) memcpy(high + o->x0, high + FIELD_W + o->x0, (size_t)(o->x1 - o->x0 + 1) * sizeof *high);
    }
    for (int y = o->y0; y <= o->y1; y++) memcpy(shadow + y * FIELD_W + o->x0, full + y * FIELD_W + o->x0, (size_t)(o->x1 - o->x0 + 1) * sizeof *full);
    spread(o, shadow, turned, 9);
    for (int y = o->y0; y <= o->y1; y++) for (int x = o->x0; x <= o->x1; x++) {
        const int i = y * FIELD_W + x;
        uint16_t *to = o->field + i * 4;
        to[0] = half(full[i]), to[1] = half(high[i]), to[2] = half(shadow[i]);
    }
}

// --- The glass

static void move_pane(Opening *o, float dt) {
    float t = o->t, since = t - OPENS, wide = sprung(since, 0.62f, 0.07f), settled = ease(0.04f, 0.40f, since), whole = ease(o->grows, o->ends, t);
    // While little stands in it, it is shown larger, where there is room.
    float larger = clampf((o->screen_w - 60) / BAR_W, 1, 1.75f), seed = 2 * 0.60f * DROP_R * 0.64f / larger;
    o->zoom = between(larger, 1, whole);
    o->at_x = o->to_x * whole;
    o->at_y = o->to_y * whole;
    o->w = between(seed, BAR_W, wide) + (FULL_W - BAR_W) * whole;
    float h = BAR_H;
    for (int i = 0; i < o->list_count; i++) h += (o->lists[i].h - (i ? o->lists[i - 1].h : BAR_H)) * sprung(t - o->lists[i].at + 0.02f, 0.40f, 0.05f);
    o->h = settled < 1 ? between(seed, BAR_H, settled) : between(h, FULL_H, whole);
    float round = fminf(o->w, o->h) / 2;
    o->radius = between(round, fminf(26, round), ease(0, 0.4f, since));
    o->seen = ease(0.03f, 0.24f, since);
    o->shade = ease(0.08f, 0.46f, since);
    o->lens = fminf(between(26, 8, ease(0, 0.42f, since)), o->radius);
    // The light on the chosen row goes from one to the next.
    int now = -1;
    for (int i = 0; i < o->list_count; i++) if (t >= o->lists[i].at) now = i;
    if (now < 0) return;
    const OpeningList *l = &o->lists[now];
    const float to[5] = { ROWS_AT, l->emoji ? TILE_FACE : is_answer(l) ? ANSWER_FACE : ROW_FACE, l->emoji ? TILES_AT : LIT_AT, 12, l->emoji ? TILE_FACE : BAR_W - 2 * LIT_AT }, w = turns(0.34f);
    for (int i = 0; i < 5; i++) {
        if (now == 0 && t - l->at < 0.03f) o->lit[i] = to[i], o->lit_v[i] = 0;
        o->lit_v[i] += (w * w * (to[i] - o->lit[i]) - 2 * w * o->lit_v[i]) * dt;
        o->lit[i] += o->lit_v[i] * dt;
    }
}

#define STEP (1.0f / 480.0f)

// Goes on by `seconds`. Anything longer than a hiccup is made up for by being late.
static void opening_go(Opening *o, float seconds) {
    int steps = (int)lroundf(clampf(seconds, 0, 0.05f) / STEP);
    for (int i = 0; i < steps; i++) {
        if (o->t < LETS_GO) o->neck_from = o->drop - o->top - 60;
        if (o->t < OPENS + 0.9f) {
            move_drop(o, STEP);
            move_bits(o, STEP);
        }
        move_pane(o, STEP);
        o->t += STEP;
    }
}

static bool opening_done(const Opening *o) { return o->t >= o->ends; }

// Somebody has seen enough. Returns whether the glass is there by now, which then becomes the window at once: what was to
// come is left out, but for words whose place the caret is on its way to. Once the glass is on its way, nothing makes it
// faster, and it does not go before the last of the liquid is in it.
static bool opening_cut(Opening *o) {
    if (o->t < OPENS + 0.24f) return false;
    if (o->cut || o->t >= o->grows - 0.10f) return true;
    o->cut = true;
    while (o->list_count && o->lists[o->list_count - 1].at > o->t) o->list_count--;
    while (o->ask_count && o->asks[o->ask_count - 1].at - 0.17f > o->t) o->ask_count--;
    o->grows = fmaxf(o->t, OPENS + 0.80f) + 0.10f;
    o->ends = o->grows + 0.75f;
    return true;
}

// --- What the shader gets

#define SHOWN 6
#define UNIFORMS (10 + 2 * SHOWN)

typedef struct { float v[UNIFORMS][4]; } OpeningLook;

static void show_part(OpeningLook *l, int *n, OpeningPart part, float x, float y, float a, float from, float width, bool back) {
    if (a <= 0.002f || *n == SHOWN) return;
    float *at = l->v[8 + *n * 2], *how = l->v[9 + *n * 2];
    at[0] = x, at[1] = y, at[2] = part.y, at[3] = part.h;
    // Shown up to `from`, over `width` points, or from there on when it runs `back`.
    how[0] = a, how[1] = from, how[2] = width, how[3] = back;
    (*n)++;
}

// `scale` is pixels to a point, and `gone` how much of all of it is gone again.
static OpeningLook opening_look(const Opening *o, float scale, float gone) {
    OpeningLook l = {};
    const float t = o->t, since = t - OPENS, solid = 1 - ease(OPENS + 0.12f, OPENS + 0.50f, t);
    int n = 0;
    // The desktop is half there again by the time the glass has its place.
    float dim = (ease(0, 1.0f, t) * 0.35f + ease(NAMED - 0.6f, NAMED + 0.6f, t) * 0.30f) * (1 - 0.5f * ease(o->grows, o->ends, t));
    memcpy(l.v[0], (float[4]){ o->screen_w, o->screen_h, scale, o->light }, 16);
    memcpy(l.v[1], (float[4]){ o->left, o->top, dim, 1 - gone }, 16);
    memcpy(l.v[2], (float[4]){ o->w, o->h, o->radius, o->zoom }, 16);
    memcpy(l.v[3], (float[4]){ since > 0 ? o->seen : 0, o->shade, o->lens, soft(230, 480, o->h) }, 16);
    memcpy(l.v[4], (float[4]){ o->there, solid, ease(OPENS - 0.04f, OPENS + 0.72f, t), 1 - 0.9f * ease(OPENS + 0.02f, OPENS + 0.62f, t) }, 16);
    // The caret goes with the letters, and back to the start for the next words.
    float caret = 0, leaves = ease(o->grows - 0.10f, o->grows + 0.14f, t);
    int asked = -1;
    for (int a = 0; a < o->ask_count; a++) {
        const OpeningAsk *k = &o->asks[a];
        float typed = 0;
        if (t < k->at - 0.2f) break;
        for (int i = 0; i < k->letters; i++) typed += (k->x[i + 1] - k->x[i]) * soft(k->at + typed_at(i), k->at + typed_at(i) + 0.05f, t);
        caret = between(caret, 0, a ? ease(k->at - 0.16f, k->at - 0.01f, t) : 0) + typed;
        if (t >= k->at) asked = a;
    }
    show_part(&l, &n, o->lead_part, 0, 0, ease(0.24f, 0.52f, since) * (1 - leaves), 1e4f, 1, false);
    show_part(&l, &n, o->hint_part, 0, 0, ease(0.28f, 0.58f, since) * (1 - soft(ASKS - 0.02f, ASKS + 0.05f, t)) * (1 - leaves), 1e4f, 1, false);
    for (int a = 0; a <= asked; a++) {
        const OpeningAsk *k = &o->asks[a];
        float seen = (1 - leaves) * (1 - soft(k->end, k->end + 0.12f, t));
        // Such words move on with each letter, and the caret stays where it is.
        if (k->back) {
            float left = a == asked ? k->x[k->letters] - caret : 0;
            show_part(&l, &n, o->ask_parts[a], -left, 0, seen, a == asked ? 54 + left + 0.6f : -1e4f, 0.7f, true);
        } else show_part(&l, &n, o->ask_parts[a], 0, 0, seen, a == asked ? 54 + caret - 0.6f : 1e4f, 0.7f, false);
    }
    float lit = 0;
    for (int i = 0; i < o->list_count; i++) {
        const OpeningList *k = &o->lists[i];
        float off = i + 1 < o->list_count ? o->lists[i + 1].at : o->grows - 0.02f, a = ease(k->at, k->at + 0.19f, t) * (1 - ease(off - 0.01f, off + 0.11f, t));
        // Emoji come in one after the other.
        show_part(&l, &n, o->list_parts[i], 0, BAR_H, a, k->emoji ? -120 + 900 * (t - k->at) / 0.42f : 1e4f, k->emoji ? 120 : 1, false);
        if (t >= k->at) lit = i ? 1 : ease(k->at, k->at + 0.19f, t);
        for (int j = 0; j < k->tick_count && t >= k->ticks[j].at; j++)
            memcpy(l.v[UNIFORMS - 1], (float[4]){ k->ticks[j].from, k->ticks[j].to, o->list_parts[i].y, (float)(j + 1) * (o->list_parts[i].h + 4) }, 16);
    }
    if (asked >= 0 && o->asks[asked].back) caret = -1.4f;
    lit *= 1 - ease(o->grows - 0.03f, o->grows + 0.10f, t);
    memcpy(l.v[5], (float[4]){ o->lit[0], o->lit[1], o->lit[2], o->lit[3] }, 16);
    float typing = t < ASKS || t > o->grows ? 0.5f + 0.5f * clampf(cosf((since - 0.6f) * 5.8f) * 2.2f + 0.9f, -1, 1) : 1;
    memcpy(l.v[6], (float[4]){ lit * (o->light ? 0.075f : 0.105f), 54.6f + caret, ease(0.32f, 0.58f, since) * typing * (1 - leaves), o->lit[4] }, 16);
    float comes = ease(NAMED + 0.12f, NAMED + 0.85f, t), goes = soft(MELTS - 0.28f, MELTS + 0.08f, t);
    memcpy(l.v[7], (float[4]){ o->name_part.y, NAME_H, fmaxf(1 - comes, goes), 588 - 72 + 8 * (1 - comes) - 6 * goes }, 16);
    memcpy(l.v[UNIFORMS - 2], (float[4]){ o->right, o->at_x, o->at_y, 0 }, 16);
    return l;
}

// --- The shader, for both systems: OpenGL's language and Metal's have this much in common. `u` is an OpeningLook, `field`
// the liquid and `paper` the words, and `paint` gives the color of a pixel, premultiplied, for a point of the screen.

#define SHADER(...) #__VA_ARGS__
static const char k_opening[] = SHADER(
float soft_step(float a, float b, float v) { float t = clamp((v - a) / (b - a), 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }
vec3 to_linear(vec3 c) { return mix(c / 12.92, pow((max(c, vec3(0.0)) + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c)); }
vec3 to_stored(vec3 c) { return mix(c * 12.92, 1.055 * pow(max(c, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c)); }

float box_at(vec2 p, vec2 size, float r) {
    vec2 q = abs(p) - size * 0.5 + r;
    return length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - r;
}

vec2 box_normal(vec2 p, vec2 size, float r) {
    vec2 q = abs(p) - size * 0.5 + r;
    vec2 n = min(q.x, q.y) > 0.0 ? normalize(q) : (q.x > q.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0));
    return n * vec2(p.x < 0.0 ? -1.0 : 1.0, p.y < 0.0 ? -1.0 : 1.0);
}

vec3 liquid(vec2 p) {
    vec2 size = vec2(720.0, 450.0);
    vec2 c = (p - vec2(0.0, u[1].y)) / 2.0 - 0.5;
    vec2 i = floor(c);
    vec2 f = c - i;
    vec2 g = 1.0 - f;
    vec2 a = g * g * g / 6.0;
    vec2 b = (3.0 * f * f * f - 6.0 * f * f + 4.0) / 6.0;
    vec2 d = f * f * f / 6.0;
    vec2 e = 1.0 - a - b - d;
    vec2 low = a + b;
    vec2 high = e + d;
    vec2 near_ = (i - 0.5 + b / low) / size;
    vec2 far_ = (i + 1.5 + d / high) / size;
    return (field_at(near_).xyz * low.x + field_at(vec2(far_.x, near_.y)).xyz * high.x) * low.y
        + (field_at(vec2(near_.x, far_.y)).xyz * low.x + field_at(far_).xyz * high.x) * high.y;
}

float lamp(vec2 p, vec2 at, vec2 size, float s) {
    vec2 q = abs(p - at);
    return (1.0 - soft_step(size.x - s, size.x + s, q.x)) * (1.0 - soft_step(size.y - s, size.y + s, q.y));
}

vec3 room(vec3 n) {
    vec2 p = n.xy / (1.001 + n.z);
    float a = lamp(p, vec2(-0.35, -0.45), vec2(0.13, 0.075), 0.085) * 15.0;
    float b = lamp(p, vec2(0.52, 0.30), vec2(0.012, 0.17), 0.07) * 3.2;
    float f = 0.05 + 0.16 * clamp(0.45 - p.y, 0.0, 1.0);
    return a * vec3(1.0, 0.965, 0.94) + b * vec3(1.0, 0.93, 0.92) + f * vec3(1.0, 0.99, 1.05);
}

vec4 over(vec4 under, vec3 c, float a) { return vec4(under.rgb * (1.0 - a) + c * a, under.a * (1.0 - a) + a); }

vec4 glass(vec2 p, vec4 under) {
    float zoom = u[2].w;
    vec2 size = u[2].xy;
    vec2 q = (p - vec2(720.0, 450.0) - u[20].yz) / zoom;
    float d = box_at(q, size, u[2].z);
    float light = u[0].w;
    float fall = max(box_at(q - vec2(0.0, 16.0), size, u[2].z), 0.0);
    float px = u[0].z * zoom;
    under = over(under, vec3(0.0), (light > 0.5 ? 0.20 : 0.40) * u[3].x * soft_step(0.0, 0.35, u[3].y) * exp(-fall / 28.0) * clamp(d * px + 0.5, 0.0, 1.0));
    if (d > 1.0) return under;
    vec2 n = box_normal(q, size, u[2].z);
    float deep = max(-d, 0.0);
    float slope = 1.0 - clamp(deep / u[3].z, 0.0, 1.0);
    vec2 at = q + size * 0.5;
    float low = soft_step(0.0, 1.0, 1.0 - (size.y - at.y) / 200.0) * u[3].w;
    float right = u[20].x;
    at.x = mix(at.x, size.x - at.x, right);
    vec3 body = light > 0.5 ? vec3(0.965, 0.965, 0.975) : vec3(0.028, 0.024, 0.027);
    float a = u[3].y * mix(light > 0.5 ? 0.94 : 0.972, light > 0.5 ? 0.72 : 0.60, low);
    vec4 g = vec4(body * a, a);
    float up = 0.5 + 0.5 * dot(n, vec2(-0.33, -0.94));
    float down = 0.5 + 0.5 * dot(n, vec2(0.33, 0.94));
    float rim = (1.0 - soft_step(0.2, 1.9, abs(deep - 0.6))) * (0.34 * pow(up, 2.2) + 0.20 * pow(down, 5.0) + 0.06);
    if (light > 0.5) { g = over(g, vec3(0.0), rim * 0.18); } else { g = over(g, vec3(1.0), rim); }
    float still = clamp((u[3].z - 12.0) / 14.0, 0.0, 1.0) * (1.0 - u[3].y);
    if (still > 0.0) {
        float up_ = sqrt(max(1.0 - slope * slope, 0.0));
        g = over(g, vec3(1.0), clamp(dot(room(normalize(vec3(n * slope * 2.0 * up_, 1.0 - 2.0 * slope * slope + 0.001))), vec3(0.333)) * (0.05 + 0.75 * pow(slope, 4.0)) * still * 0.5, 0.0, 0.8));
    }
    vec3 ink = light > 0.5 ? vec3(0.0) : vec3(1.0);
    if (u[6].x > 0.0) {
        float r = box_at(at - vec2(u[5].z + u[6].w * 0.5, u[5].x + u[5].y * 0.5), vec2(u[6].w, u[5].y), u[5].w);
        g = over(g, ink, u[6].x * clamp(0.5 - r * px, 0.0, 1.0));
        float button = length(at - vec2(524.0, u[5].x + u[5].y * 0.5)) - 12.0;
        g = over(g, ink, u[6].x * 1.1 * clamp((u[6].w - 490.0) / 45.0, 0.0, 1.0) * clamp(0.5 - button * px, 0.0, 1.0));
    }
    for (int i = 0; i < 6; i++) {
        vec4 place = u[8 + i * 2];
        vec4 how = u[9 + i * 2];
        vec2 o = at - place.xy;
        if (how.x <= 0.0 || o.y < 0.0 || o.y >= place.w || o.x < 0.0 || o.x >= 560.0) continue;
        vec2 from = vec2(mix(o.x, 560.0 - o.x, right), o.y + place.z);
        if (u[21].w > 0.0 && abs(place.z - u[21].z) < 0.5 && from.x >= u[21].x && from.x < u[21].y) from.y += u[21].w;
        vec4 w = paper_at(from);
        float s = how.x * clamp((how.y - o.x - o.y * 0.8 * step(2.0, how.z)) * (1.0 - 2.0 * how.w) / how.z + 0.5, 0.0, 1.0);
        if (place.y > 1.0) s *= soft_step(0.0, 10.0, -d);
        g = g * (1.0 - w.a * s) + w * s;
    }
    vec2 c = abs(at - vec2(u[6].y, 28.0)) - vec2(0.75, 11.5);
    g = over(g, vec3(0.878, 0.141, 0.247), u[6].z * clamp(0.5 - max(c.x, c.y) * px, 0.0, 1.0));
    float cover = clamp(0.5 - d * px, 0.0, 1.0) * u[3].x;
    vec3 c3 = to_linear(g.rgb / max(g.a, 0.0001));
    return over(under, c3, g.a * cover);
}

vec4 name_on(vec2 p, vec4 under) {
    float away = u[7].z;
    vec2 at = vec2(p.x - 720.0 + 280.0, p.y - u[7].w);
    if (away >= 1.0 || at.y < -20.0 || at.y > u[7].y + 20.0 || abs(p.x - 720.0) > 280.0) return under;
    float r = away * away * 9.0;
    float s = 0.0;
    float sum = 0.0;
    for (int i = 0; i < 25; i++) {
        float k = float(i);
        float far = sqrt(k / 24.0);
        vec2 q = at + r * far * vec2(cos(k * 2.39996), sin(k * 2.39996));
        float w = 1.0 - 0.6 * far * far;
        s += w * (q.y > 0.5 && q.y < u[7].y - 0.5 ? paper_at(vec2(q.x, q.y + u[7].x)).a : 0.0);
        sum += w;
        if (r < 0.05) break;
    }
    return over(under, vec3(u[0].w > 0.5 ? 0.012 : 0.93), s / sum * (1.0 - soft_step(0.35, 1.0, away)) * 0.96);
}

vec4 blood_on(vec2 p, vec4 under) {
    vec2 o = (p - vec2(0.0, u[1].y)) / vec2(1440.0, 900.0);
    if (o.x <= 0.0 || o.x >= 1.0 || o.y >= 1.0) return under;
    float shade = liquid(p - vec2(3.0, 18.0)).z * u[4].y;
    under = over(under, vec3(0.022, 0.0, 0.0), (u[0].w > 0.5 ? 0.30 : 0.58) * shade);
    vec3 here = liquid(p);
    if (here.x < 0.02) return under;
    vec3 dx = (liquid(p + vec2(0.7, 0.0)) - liquid(p - vec2(0.7, 0.0))) / 1.4;
    vec3 dy = (liquid(p + vec2(0.0, 0.7)) - liquid(p - vec2(0.0, 0.7))) / 1.4;
    float edge = clamp(0.5 + (here.x - 0.5) / (length(vec2(dx.x, dy.x)) + 0.00001) * u[0].z, 0.0, 1.0);
    vec2 slope = vec2(dx.y, dy.y) * u[4].w;
    float h = sqrt(2.0 * max(here.y, 0.0) * u[4].w + 0.05);
    vec3 n = vec3(-slope, 0.0) / (sqrt(dot(slope, slope) + h * h * 0.92) + 0.00001);
    n.z = sqrt(clamp(1.0 - dot(n.xy, n.xy), 0.0, 1.0));
    float deep = h / 46.0;
    vec3 sun = vec3(-0.46, -0.62, 0.64);
    float lit = clamp(dot(n, sun) * 0.62 + 0.38, 0.0, 1.0);
    float through = clamp(-dot(n.xy, sun.xy) * 1.35, 0.0, 1.0);
    through = through * through * (0.35 + 0.65 * n.z) * 1.9;
    float dark = exp(-deep * 0.62);
    vec3 c = vec3(0.012 + 0.30 * lit * lit * (0.30 + 0.70 * dark) + 0.60 * through,
        0.0008 + 0.006 * lit * dark + 0.030 * through * through,
        0.0020 + 0.010 * lit * dark + 0.022 * through * through);
    float shine = min(0.035 + 0.965 * pow(1.0 - n.z, 5.0), 0.62);
    c += room(vec3(2.0 * n.z * n.xy + (p - vec2(720.0, 450.0)) * 0.0003, 2.0 * n.z * n.z - 1.0)) * shine;
    float a = 1.0 - 0.22 * exp(-deep * 3.0);
    vec4 wet = over(under, c, edge * a);
    float open_ = u[4].z;
    if (open_ <= 0.0) return wet;
    vec2 q = abs(p - vec2(720.0, 450.0)) * 2.0 / (u[2].xy * u[2].w);
    float rim = min(pow(q.x * q.x * q.x + q.y * q.y * q.y, 0.3333), 1.0);
    float left = edge * (1.0 - soft_step(0.0, 1.0, open_ * 1.14 - rim * 0.14));
    float full = 1.0 - soft_step(0.0, 1.0, (1.0 - u[4].y) * 1.25 - rim * 0.25);
    vec4 stain = vec4(under.rgb * exp(-left * vec3(0.4, 2.6, 2.3)) + left * vec3(0.16, 0.003, 0.005), 1.0 - (1.0 - under.a) * exp(-left * 1.7));
    return mix(stain, wet, full);
}

vec4 paint(vec2 at, float noise) {
    vec2 p = at + u[1].xy;
    float dim = u[1].z;
    vec4 c = vec4((u[0].w > 0.5 ? vec3(0.80, 0.80, 0.83) : vec3(0.004, 0.003, 0.005)) * dim, dim);
    if (u[3].x > 0.0) c = glass(p, c);
    c = name_on(p, c);
    if (u[4].x > 0.5) c = blood_on(p, c);
    c *= u[1].w;
    vec3 stored = to_stored(clamp(c.rgb / max(c.a, 0.0001), 0.0, 1.0)) + (noise - 0.5) / 255.0;
    return vec4(clamp(stored, 0.0, 1.0) * c.a, c.a);
}
);
