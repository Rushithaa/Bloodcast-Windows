// Right to left. Bloodcast lays itself out from left to right in every language, and for one that is written the other way
// each finished frame is turned round as in a mirror: what is drawn changes places, while words, pictures and logos stay as
// they are. Where the pointer is and what a screen reader is told turn with it. Both platforms include this.
//
// In a field with words it is different. Where its letters begin and what is marked is counted from the left, so all that
// is in it moves aside as one.

enum { TURN_PALETTE, TURN_SETTINGS, TURN_WINDOWS };
enum { TURN_FIELDS = 32, TURN_PARTS = 6 };

typedef struct {
    float width; // of the window, or 0 while it is not turned
    int   count, held;
    float fields[TURN_FIELDS][5]; // x, y, width and height of the room for the words, and how wide those are
} Turned;

static Turned turned[TURN_WINDOWS];
static struct { void *at, *kept; size_t size, room; } turn_parts[TURN_PARTS];

// How far the words in a field move.
static float turn_aside(const Turned *t, const float *f) {
    float room = f[2] - f[4];
    return t->width - 2 * f[0] - f[2] + (room > 0 ? room : 0);
}

static const float *turn_field(const Turned *t, float x, float y) {
    for (int i = 0; i < t->count; i++) {
        const float *f = t->fields[i];
        if (f[4] > 0 && x >= f[0] && x <= f[0] + f[2] && y >= f[1] && y <= f[1] + f[3]) return f;
    }
    return NULL;
}

// Where a box that is `w` wide goes. It is in a field when that has its middle, and is no part of the field itself.
static float turn_box(const Turned *t, float x, float y, float w, float h) {
    const float *f = turn_field(t, x + w / 2, y + h / 2);
    return f && w < f[2] - 1 ? x + turn_aside(t, f) : t->width - x - w;
}

// Where the pointer is for the layout. Pressed in a field, it stays in there until it is let go.
static float turn_pointer(Turned *t, float x, float y, bool down, bool up) {
    if (!(t->width > 0)) return x;
    const float *f = t->held > 0 && t->held <= t->count ? t->fields[t->held - 1] : turn_field(t, t->width - x, y);
    if (down) t->held = f ? (int)((f - t->fields[0]) / 5) + 1 : 0;
    if (up) t->held = 0;
    if (!f) return t->width - x;
    x -= turn_aside(t, f);
    // Beside words that are shorter than the field.
    return x < f[0] && f[4] < f[2] ? f[0] : x;
}

static void turn_clip(const Turned *t, float *c) {
    // Nothing at all means no clip.
    if (c[0] != 0 || c[1] != 0 || c[2] != 0 || c[3] != 0) c[0] = t->width - c[0] - c[2];
}

static void turn_lanes(uint16_t *of) {
    uint16_t top = of[0], low = of[2];
    of[0] = of[1], of[1] = top;
    of[2] = of[3], of[3] = low;
}

static uint8_t *turn_keep(int part, const void *at, size_t size) {
    typeof(*turn_parts) *p = &turn_parts[part];
    p->at = NULL;
    if (size > p->room) {
        void *grown = realloc(p->kept, size * 2);
        if (!grown) return NULL;
        p->kept = grown;
        p->room = size * 2;
    }
    if (!size) return NULL;
    memcpy(p->kept, at, size);
    p->at = (void *)at;
    p->size = size;
    return p->at;
}

// Words are cut off at the height of the system's letters, and many scripts reach further down. This gives them room, and
// leaves them where they are.
static void turn_room(uint8_t *run) {
    float *f = (float *)run, zoom = 1;
    uint16_t sixteenths;
    memcpy(&sixteenths, run + 40, sizeof sixteenths);
    if ((run[43] & 0x48) == 0x48) zoom = f[7] > 0 ? f[7] : f[6] > 0 ? f[6] : 1;
    float size = sixteenths / 16.0f * zoom, more = size * 0.35f;
    if (f[3] <= size * 2.2f) {
        // From 2.2 on it would count as several lines.
        more = fminf(more, (size * 2.15f - f[3]) / 2);
        if (more > 0) f[1] -= more, f[3] += 2 * more;
    }
#ifdef __APPLE__
    else {
        // Only below the last line, and less than another line needs.
        float line = size * 1.1934f, left = f[3] - floorf(f[3] / line + 0.05f) * line;
        more = fminf(more, line * 0.9f - left);
        if (more > 0) f[3] += more;
    }
#endif
}

// Turns the parts of a frame where they are, until `bloodcast_turn_back`. Their bytes are those of native/linux/frame.h.
void bloodcast_turn_frame(uint64_t window, float width, const float *fields, size_t numbers, const void *quads, size_t quad_count, const void *tris, size_t tri_count,
        const void *runs, size_t run_count, const void *strokes, size_t stroke_count, const void *images, size_t image_count, const void *clips, size_t clip_count) {
    if (window >= TURN_WINDOWS) return;
    Turned *t = &turned[window];
    t->width = width;
    t->count = numbers / 5 < TURN_FIELDS ? (int)(numbers / 5) : TURN_FIELDS;
    memcpy(t->fields, fields, (size_t)t->count * sizeof *t->fields);
    uint8_t *p = turn_keep(2, runs, run_count * 64);
    for (size_t i = 0; p && i < run_count; i++) turn_room(p + i * 64);
    if (!(width > 0)) { t->held = 0; return; }
    p = turn_keep(0, quads, quad_count * 80);
    for (size_t i = 0; p && i < quad_count; i++, p += 80) {
        float *f = (float *)p;
        f[0] = turn_box(t, f[0], f[1], f[2], f[3]);
        turn_clip(t, f + 4);
        turn_lanes((uint16_t *)(p + 40));
    }
    p = turn_keep(1, tris, tri_count * 64);
    for (size_t i = 0; p && i < tri_count; i++, p += 64) for (int k = 0; k < 3; k++) ((float *)p)[2 * k] = width - ((float *)p)[2 * k];
    p = turn_parts[2].at;
    for (size_t i = 0; p && i < run_count; i++, p += 64) {
        float *f = (float *)p;
        const float *in = NULL;
        // The words of a field that is too short for them begin somewhere before it.
        for (int k = 0; k < t->count && !in; k++) {
            const float *at = t->fields[k];
            float middle = f[1] + f[3] / 2;
            if (at[4] > 0 && middle >= at[1] && middle <= at[1] + at[3] && f[0] < at[0] + at[2] && f[0] + f[2] > at[0]) in = at;
        }
        if (in) f[0] += turn_aside(t, in);
        else {
            f[0] = width - f[0] - f[2];
            f[12] = -f[12];
            uint8_t side = p[43] & 3;
            uint16_t size;
            memcpy(&size, p + 40, sizeof size);
            // Several lines in a typewriter's letters are code or a file, which nobody reads from the right.
            bool code = p[42] == 4 && f[3] > size / 16.0f * 2.2f;
            if (side != 1 && !code) p[43] = (uint8_t)((p[43] & ~3) | (side ? 0 : 2));
        }
        // With this bit the clip is one of `clips`.
        if (!(p[43] & 0x40)) turn_clip(t, f + 4);
    }
    p = turn_keep(3, strokes, stroke_count * 64);
    for (size_t i = 0; p && i < stroke_count; i++, p += 64) {
        float *f = (float *)p;
        uint32_t kind;
        memcpy(&kind, p + 60, sizeof kind);
        f[0] = width - f[0];
        if (kind == 2) { // a part of a circle: its middle, and from which angle to which
            float from = f[2];
            f[2] = (float)M_PI - f[3];
            f[3] = (float)M_PI - from;
        } else {
            f[2] = width - f[2];
            f[4] = width - f[4];
        }
    }
    p = turn_keep(4, images, image_count * 64);
    for (size_t i = 0; p && i < image_count; i++, p += 64) {
        float *f = (float *)p;
        f[0] = width - f[0] - f[2];
        turn_clip(t, f + 4);
    }
    p = turn_keep(5, clips, clip_count * 32);
    for (size_t i = 0; p && i < clip_count; i++, p += 32) {
        float *f = (float *)p, top = f[4], low = f[6];
        turn_clip(t, f);
        f[4] = f[5], f[5] = top;
        f[6] = f[7], f[7] = low;
    }
}

// Puts the frame back as it was: Blood goes on from it.
void bloodcast_turn_back(void) {
    for (int i = 0; i < TURN_PARTS; i++) {
        if (turn_parts[i].at) memcpy(turn_parts[i].at, turn_parts[i].kept, turn_parts[i].size);
        turn_parts[i].at = NULL;
    }
}
