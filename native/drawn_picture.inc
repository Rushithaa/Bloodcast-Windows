// Pictures that are drawings (SVG). A sign in one color would be black on black, so it gets the ink of Bloodcast's own signs, and
// stands small in the middle of its place, in a row on the tile that they have too. A drawing in colors stays as it is and fills its place.
#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#ifndef _WIN32
#include <strings.h>
#endif

#include "tile.inc"

// The side of such a sign, in points: alone, and on the tile in a row.
#define SIGN_SIDE 48.0
#define SIGN_IN_ROW 14.0

// Whether all that is called `name` is a gradient. That has nothing in it that could name another.
static bool is_shade(const char *all, size_t len, const char *name, size_t size) {
    bool is = false;
    for (const char *end = all + len, *at = all; (at = memmem(at, (size_t)(end - at), name, size)); at += size) {
        if (at == all || (at[-1] != '"' && at[-1] != '\'') || at + size == end || at[size] != at[-1]) continue;
        const char *tag = at;
        while (tag > all && *tag != '<') tag--;
        // Behind a `<` within quotes another tag could hide.
        if (end - tag < 15 || (strncmp(tag, "<linearGradient", 15) && strncmp(tag, "<radialGradient", 15))) return false;
        is = true;
    }
    return is;
}

// Whether the rule that opens at `to` is only for shapes of some classes: `.a, .b {`.
static bool for_classes(const char *from, const char *to) {
    do {
        while (to > from && strchr(" \t\r\n", to[-1])) to--;
        const char *stop = to;
        while (to > from && (isalnum((unsigned char)to[-1]) || to[-1] == '-' || to[-1] == '_')) to--;
        if (to == stop || to <= from || *--to != '.') return false;
        while (to > from && strchr(" \t\r\n", to[-1])) to--;
    } while (to > from && *--to == ',');
    return strchr("}>[", *to) != NULL;
}

// Whether a drawing can be drawn in no time. Nobody can stop one that is being drawn, and one that names its own parts within each
// other is a small file with millions of shapes. So is a picture in it, or a filter over a large part of nowhere.
static bool is_short_work(const char *all, size_t len) {
    static const char *const heavy[] = { "filter", "image", "feImage", "marker", "script" };
    const char *end = all + len, *style = NULL;
    size_t shapes = 0, classes = 0, names = 0, parts = 0, styled = 0;
    bool wide = false;
    for (const char *at = all; at < end; at++) {
        size_t left = (size_t)(end - at);
        // Letters by their number, or a backslash in a style, could spell any of these.
        if (!*at || (*at == '&' && left > 1 && at[1] == '#') || (style && *at == '\\')) return false;
        if (*at == '<') {
            if (left > 7 && !strncmp(at, "</style", 7)) style = NULL;
            const char *tag = at + 1, *stop = tag;
            while (stop < end && !strchr(" \t\r\n/>", *stop)) if (*stop++ == ':') tag = stop;
            for (size_t i = 0; i < sizeof heavy / sizeof *heavy; i++) if ((size_t)(stop - tag) == strlen(heavy[i]) && !strncmp(tag, heavy[i], (size_t)(stop - tag))) return false;
            if (stop - tag == 5 && !strncmp(tag, "style", 5) && at[1] != '/') style = at;
            shapes++;
        }
        if (left > 5 && !strncmp(at, "class", 5)) classes++;
        if (style && *at == '{' && !for_classes(style, at)) wide = true;
        bool link = left > 4 && !strncmp(at, "href", 4);
        if (!link && (left < 4 || strncasecmp(at, "url(", 4))) continue;
        const char *name = at + 4;
        while (name < end && strchr(" \t\r\n=\"'", *name)) name++;
        if (name == end || *name != '#') continue;
        const char *stop = ++name;
        while (stop < end && !strchr("\"')> \t\r\n", *stop)) stop++;
        if (++names * len > (size_t)1 << 28) return false;
        if (stop > name && !is_shade(all, len, name, (size_t)(stop - name))) *(style ? &styled : &parts) += 1;
    }
    // A style counts for each shape that can have it.
    parts += styled * (wide ? shapes : classes);
    double work = (double)shapes;
    for (size_t i = 0; i < parts && work < 1e6; i += 3) work *= 3;
    return parts <= 20 && work <= 1e5;
}

static bool is_drawing(const uint8_t *bytes, size_t len) {
    // What names other texts can make a small file endless.
    if (len < 5 || len > (1 << 20) || memmem(bytes, len, "<!ENTITY", 8) || memmem(bytes, len, "<!ATTLIST", 9)) return false;
    size_t at = 0;
    while (at < len && (bytes[at] <= ' ' || bytes[at] == 0xEF || bytes[at] == 0xBB || bytes[at] == 0xBF)) at++;
    return at < len && bytes[at] == '<' && memmem(bytes, len < 4096 ? len : 4096, "<svg", 4) && is_short_work((const char *)bytes, len);
}

// Whether something that reads every kind of picture could still take it for a drawing, also one in other letters or packed.
static bool is_like_drawing(const uint8_t *bytes, size_t len) {
    size_t at = 0;
    while (at < len && strchr(" \t\r\n", bytes[at])) at++;
    return at == len || strchr("<\xEF\xFE\xFF\x1F", bytes[at]) ? !(len > 2 && bytes[0] == 0xFF && bytes[1] == 0xD8) : false;
}

// Whether all that can be seen of these straight pixels is one shade of grey.
static bool is_sign(const uint8_t *rgba, size_t count) {
    int least = 256, most = -1;
    for (size_t i = 0; i < count; i++) {
        const uint8_t *p = rgba + i * 4;
        if (p[3] < 128) continue;
        for (int k = 0; k < 3; k++) {
            if (p[k] < least) least = p[k];
            if (p[k] > most) most = p[k];
        }
    }
    return most >= 0 && most - least <= 16;
}

// Whether a picture of points is such a sign too: in one shade, and clear between its lines. What is white all over is none.
static bool is_mark(const uint8_t *rgba, size_t w, size_t h) {
    if (!is_sign(rgba, w * h)) return false;
    size_t left = w, right = 0, top = h, low = 0, seen = 0;
    for (size_t y = 0; y < h; y++) for (size_t x = 0; x < w; x++) {
        if (rgba[(y * w + x) * 4 + 3] < 128) continue;
        if (x < left) left = x;
        if (x + 1 > right) right = x + 1;
        if (y < top) top = y;
        low = y + 1;
        seen++;
    }
    return seen * 10 < (right - left) * (low - top) * 9;
}

// How round the corners are, in points, of a picture that is so large. A flag in a row would be a pill with those of an icon.
static double corner_of(double radius, double w, double h) {
    double part = fmin(1, fmin(w, h) / (3.6 * radius));
    return radius > 0 ? radius * part * part : 0;
}

static double sign_side(double w, double h) { return fmax(w, h) <= TILE_SIDE ? SIGN_IN_ROW : fmin(SIGN_SIDE, fmin(w, h)); }

static void in_ink(uint8_t *rgba, size_t count, uint32_t ink) {
    for (size_t i = 0; i < count; i++) for (int k = 0; k < 3; k++) if (rgba[i * 4 + 3]) rgba[i * 4 + k] = (uint8_t)(ink >> (16 - 8 * k));
}
