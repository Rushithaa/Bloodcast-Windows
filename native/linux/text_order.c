// What kind of letter each one is, and in which order a line of them stands.
#include "text.h"
#include <string.h>

uint32_t bloodcast_letter_next(const uint8_t *s, uint32_t len, uint32_t *at) {
    uint32_t i = *at;
    uint8_t c = s[i++];
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    uint32_t u = more == 3 ? c & 7u : more == 2 ? c & 15u : more == 1 ? c & 31u : c;
    while (more-- > 0 && i < len && (s[i] & 0xC0) == 0x80) u = u << 6 | (s[i++] & 63u);
    *at = i;
    return u;
}

// Joiners and marks stay with the letter before them, whatever font has them.
static bool is_mark(uint32_t u) {
    if (u < 0x483) return u >= 0x300 && u <= 0x36F;
    static const uint16_t from_to[][2] = {
        {0x0483, 0x0489}, {0x0591, 0x05BD}, {0x05BF, 0x05BF}, {0x05C1, 0x05C2}, {0x05C4, 0x05C5}, {0x05C7, 0x05C7}, {0x0610, 0x061A}, {0x064B, 0x065F},
        {0x0670, 0x0670}, {0x06D6, 0x06DC}, {0x06DF, 0x06E4}, {0x06E7, 0x06E8}, {0x06EA, 0x06ED}, {0x0711, 0x0711}, {0x0730, 0x074A}, {0x07A6, 0x07B0},
        {0x07EB, 0x07F3}, {0x0816, 0x082D}, {0x0898, 0x089F}, {0x08CA, 0x0903}, {0x093A, 0x093C}, {0x093E, 0x094F}, {0x0DCA, 0x0DDF}, {0x0DF2, 0x0DF3},
        {0x0E31, 0x0E31}, {0x0E34, 0x0E3A}, {0x0E47, 0x0E4E}, {0x0EB1, 0x0EB1}, {0x0EB4, 0x0EBC}, {0x0EC8, 0x0ECE}, {0x0F18, 0x0F19}, {0x0F35, 0x0F39},
        {0x0F71, 0x0F84}, {0x0F86, 0x0F87}, {0x0F8D, 0x0FBC}, {0x102B, 0x103E}, {0x1056, 0x1059}, {0x105E, 0x1060}, {0x1062, 0x1064}, {0x1067, 0x106D},
        {0x1071, 0x1074}, {0x1082, 0x108D}, {0x135D, 0x135F}, {0x17B4, 0x17D3}, {0x1AB0, 0x1ACE}, {0x1DC0, 0x1DFF}, {0x20D0, 0x20F0}, {0x3099, 0x309A},
    };
    // From Devanagari to Malayalam each script has 128 places, laid out alike.
    if (u >= 0x900 && u < 0xD80) {
        uint32_t at = u & 127;
        if (at <= 3 || at == 0x3C || (at >= 0x3E && at <= 0x4D) || (at >= 0x51 && at <= 0x57) || at == 0x62 || at == 0x63) return true;
    }
    for (size_t i = 0; i < sizeof from_to / sizeof *from_to && u >= from_to[i][0]; i++) if (u <= from_to[i][1]) return true;
    return false;
}

// Signs that only tell how others are joined, ordered or broken. No font has to have them.
bool bloodcast_letter_silent(uint32_t u) { return (u >= 0x200B && u <= 0x200F) || (u >= 0x202A && u <= 0x202E) || (u >= 0x2060 && u <= 0x2069) || u == 0xFEFF || u == 0xAD || u == 0x61C; }

bool bloodcast_letter_follows(uint32_t u) {
    return bloodcast_letter_silent(u) || (u >= 0xFE00 && u <= 0xFE0F) || (u >= 0x1F3FB && u <= 0x1F3FF) || is_mark(u) || (u >= 0xE0020 && u <= 0xE007F);
}

// Signs that are pictures without being told so, as Unicode has it (Emoji_Presentation). All of the newest planes count,
// as hardly any other font has them.
bool bloodcast_letter_picture(uint32_t u) {
    static const uint16_t from_to[][2] = {
        {0x231A, 0x231B}, {0x23E9, 0x23EC}, {0x23F0, 0x23F0}, {0x23F3, 0x23F3}, {0x25FD, 0x25FE}, {0x2614, 0x2615}, {0x2648, 0x2653},
        {0x267F, 0x267F}, {0x2693, 0x2693}, {0x26A1, 0x26A1}, {0x26AA, 0x26AB}, {0x26BD, 0x26BE}, {0x26C4, 0x26C5}, {0x26CE, 0x26CE},
        {0x26D4, 0x26D4}, {0x26EA, 0x26EA}, {0x26F2, 0x26F3}, {0x26F5, 0x26F5}, {0x26FA, 0x26FA}, {0x26FD, 0x26FD}, {0x2705, 0x2705},
        {0x270A, 0x270B}, {0x2728, 0x2728}, {0x274C, 0x274C}, {0x274E, 0x274E}, {0x2753, 0x2755}, {0x2757, 0x2757}, {0x2795, 0x2797},
        {0x27B0, 0x27B0}, {0x27BF, 0x27BF}, {0x2B1B, 0x2B1C}, {0x2B50, 0x2B50}, {0x2B55, 0x2B55},
    };
    if (u >= 0x1F000 && u <= 0x1FAFF) return true;
    for (size_t i = 0; u >= 0x231A && i < sizeof from_to / sizeof *from_to; i++) if (u >= from_to[i][0] && u <= from_to[i][1]) return true;
    return false;
}

static bool is_rtl(uint32_t u) {
    return (u >= 0x590 && u <= 0x8FF) || (u >= 0xFB1D && u <= 0xFDFF) || (u >= 0xFE70 && u <= 0xFEFE) || (u >= 0x10800 && u <= 0x10FFF) || (u >= 0x1E800 && u <= 0x1EFFF);
}

// Letters of a script that runs from left to right.
static bool is_strong(uint32_t u) {
    if (u < 0xC0) return (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z');
    return !is_rtl(u) && !(u >= 0x2000 && u <= 0x2BFF) && !(u >= 0x3000 && u <= 0x3004) && u < 0x1F000;
}

// --- The order of a line with words that run from right to left, after Unicode's UAX #9. The signs that force an order are
// not looked at, but for the two marks.

typedef enum { TO_RIGHT, TO_LEFT, ARABIC, NUMBER, ARABIC_NUMBER, PLUS, UNIT, COMMA, MARK, NEUTRAL } Way;

static Way way_of(uint32_t u) {
    if (u >= '0' && u <= '9') return NUMBER;
    if (u == '+' || u == '-' || u == 0x2212) return PLUS;
    if (u == '#' || u == '$' || u == '%' || (u >= 0xA2 && u <= 0xA5) || u == 0xB0 || u == 0xB1 || u == 0x66A || (u >= 0x2030 && u <= 0x2034) || (u >= 0x20A0 && u <= 0x20CF)) return UNIT;
    if (u == ',' || u == '.' || u == '/' || u == ':' || u == 0xA0 || u == 0x60C || u == 0x202F) return COMMA;
    if (u == 0x200F) return TO_LEFT;
    if (u == 0x200E) return TO_RIGHT;
    if (bloodcast_letter_follows(u)) return MARK;
    if ((u >= 0x660 && u <= 0x669) || u == 0x66B || u == 0x66C) return ARABIC_NUMBER;
    if (u >= 0x6F0 && u <= 0x6F9) return NUMBER;
    if (is_rtl(u)) return u < 0x600 || (u >= 0x7C0 && u <= 0x85F) || (u >= 0xFB1D && u <= 0xFB4F) || (u >= 0x10800 && u <= 0x10CFF) ? TO_LEFT : ARABIC;
    return is_strong(u) ? TO_RIGHT : NEUTRAL;
}

// How deep each of the `n` letters is in words that run the other way: odd numbers run from right to left.
static void find_levels(uint8_t *way, size_t n, bool line_rtl) {
    uint8_t base = line_rtl ? TO_LEFT : TO_RIGHT, strong = base;
    for (size_t i = 0; i < n; i++) if (way[i] == MARK) way[i] = i ? way[i - 1] : base;
    for (size_t i = 0; i < n; i++) {
        if (way[i] <= ARABIC) strong = way[i];
        else if (way[i] == NUMBER && strong == ARABIC) way[i] = ARABIC_NUMBER;
    }
    for (size_t i = 0; i < n; i++) if (way[i] == ARABIC) way[i] = TO_LEFT;
    // What is between two digits is a part of the number.
    for (size_t i = 1; i + 1 < n; i++) {
        if (way[i - 1] == way[i + 1] && ((way[i - 1] == NUMBER && (way[i] == PLUS || way[i] == COMMA)) || (way[i - 1] == ARABIC_NUMBER && way[i] == COMMA))) way[i] = way[i - 1];
    }
    for (size_t i = 0, end; i < n; i = end) {
        for (end = i + 1; way[i] == UNIT && end < n && way[end] == UNIT; end++) {}
        if (way[i] == UNIT && ((i && way[i - 1] == NUMBER) || (end < n && way[end] == NUMBER))) memset(way + i, NUMBER, end - i);
    }
    strong = base;
    for (size_t i = 0; i < n; i++) {
        if (way[i] <= TO_LEFT) strong = way[i];
        else if (way[i] == NUMBER && strong == TO_RIGHT) way[i] = TO_RIGHT;
        else if (way[i] >= PLUS) way[i] = NEUTRAL;
    }
    for (size_t i = 0, end; i < n; i = end) {
        for (end = i + 1; way[i] == NEUTRAL && end < n && way[end] == NEUTRAL; end++) {}
        if (way[i] != NEUTRAL) continue;
        bool before = i ? way[i - 1] != TO_RIGHT : line_rtl, after = end < n ? way[end] != TO_RIGHT : line_rtl;
        memset(way + i, before == after ? before ? TO_LEFT : TO_RIGHT : base, end - i);
    }
    for (size_t i = 0; i < n; i++) way[i] = way[i] == TO_LEFT ? 1 : way[i] == TO_RIGHT ? line_rtl ? 2 : 0 : 2;
}

void bloodcast_text_levels(const uint8_t *s, uint32_t len, bool line_rtl, uint8_t *levels) {
    size_t letters = 0;
    for (uint32_t i = 0; i < len;) levels[letters++] = way_of(bloodcast_letter_next(s, len, &i));
    find_levels(levels, letters, line_rtl);
}

static bool begins_rtl(const uint8_t *s, uint32_t len) {
    for (uint32_t i = 0; i < len;) {
        Way way = way_of(bloodcast_letter_next(s, len, &i));
        if (way <= ARABIC) return way != TO_RIGHT;
    }
    return false;
}

bool bloodcast_text_turns(const uint8_t *s, uint32_t len, Runs *runs) {
    for (uint32_t i = 0; i < len;) {
        // Hebrew is the first of those scripts, and most texts have nothing from there on.
        if (s[i] < 0xD6) { i++; continue; }
        if (!is_rtl(bloodcast_letter_next(s, len, &i))) continue;
        *runs = begins_rtl(s, len) ? RUNS_LEFT : RUNS_RIGHT;
        return true;
    }
    return false;
}
