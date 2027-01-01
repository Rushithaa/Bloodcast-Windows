// A sign on a clear tile in the shape of an app's icon, as in the sidebar of the settings, so that it is as wide as the
// icons above and below it. Both systems draw it with this.
#include <math.h>
#include <stdlib.h>
#include <string.h>

// What is added to a kind of `bloodcast_draw_icon` to have it on a tile.
#define ON_TILE 4
// How wide an app's icon looks in a row.
#define TILE_SIDE 22.0f

// How much of the pixel whose middle is at `x`, `y` from the middle of the tile lies in it, when it reaches `half` far. The
// corners of an icon begin earlier than those of a circle, and end the same.
static float tile_covers(float x, float y, float half, float corner) {
    float dx = fabsf(x) - half + corner, dy = fabsf(y) - half + corner;
    float out = dx > 0 && dy > 0 ? powf(powf(dx, 2.5f) + powf(dy, 2.5f), 0.4f) : fmaxf(dx, dy);
    return fminf(1, fmaxf(0, corner - out + 0.5f));
}

// Puts a tile under the sign that alone is in `px`, straight RGBA and `side` pixels wide, and the sign in its middle.
static void put_on_tile(uint8_t *px, size_t side, float scale, bool light) {
    size_t left = side, right = 0, top = side, low = 0;
    for (size_t y = 0; y < side; y++) for (size_t x = 0; x < side; x++) {
        if (px[(y * side + x) * 4 + 3] < 96) continue;
        if (x < left) left = x;
        if (x + 1 > right) right = x + 1;
        if (y < top) top = y;
        if (y + 1 > low) low = y + 1;
    }
    uint8_t *sign = malloc(side * side * 4);
    if (!sign || left >= right) { free(sign); return; }
    memcpy(sign, px, side * side * 4);
    // Whole pixels, or its lines would blur.
    const long by_x = lroundf(((float)side - (float)(left + right)) / 2), by_y = lroundf(((float)side - (float)(top + low)) / 2);
    // As far from the middle as a whole pixel, or both edges would be half of one.
    size_t wide = (size_t)lroundf(TILE_SIDE * scale);
    if ((side - wide) % 2) wide--;
    const float half = (float)wide / 2, corner = 0.31f * 2 * half, line = scale / 2, middle = (float)side / 2, shade = light ? 0 : 1;
    for (size_t y = 0; y < side; y++) for (size_t x = 0; x < side; x++) {
        const float dx = (float)x + 0.5f - middle, dy = (float)y + 0.5f - middle, down = fminf(1, fmaxf(0, (dy + half) / (2 * half)));
        if (fabsf(dx) > half || fabsf(dy) > half) {
            px[(y * side + x) * 4 + 3] = 0;
            continue;
        }
        const float in = tile_covers(dx, dy, half, corner), rim = in - tile_covers(dx, dy, half - line, corner - line);
        float face = in * (light ? 0.07f + 0.03f * down : 0.17f - 0.08f * down);
        const float edge = fmaxf(0, rim) * (light ? 0.05f : 0.10f);
        face = edge + face * (1 - edge);
        const long sx = (long)x - by_x, sy = (long)y - by_y;
        const uint8_t *s = sx >= 0 && sy >= 0 && sx < (long)side && sy < (long)side ? sign + ((size_t)sy * side + (size_t)sx) * 4 : NULL;
        const float over = s ? (float)s[3] / 255 : 0, all = over + face * (1 - over);
        uint8_t *to = px + (y * side + x) * 4;
        for (int k = 0; k < 3; k++) to[k] = all > 0 ? (uint8_t)lroundf(((s ? (float)s[k] * over : 0) + 255 * shade * face * (1 - over)) / all) : 0;
        to[3] = (uint8_t)lroundf(all * 255);
    }
    free(sign);
}

// Whether a sign in this color is for a light panel. Above the color it can stand: 1 for a light one, 2 for a dark one.
static bool is_dark_ink(uint32_t ink) { return ink >> 24 ? ink >> 24 == 1 : (ink >> 16 & 255) * 3 + (ink >> 8 & 255) * 6 + (ink & 255) < 1280; }
