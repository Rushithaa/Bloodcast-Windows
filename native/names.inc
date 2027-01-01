// Comparing the names of files with what is typed, whatever their case and accents.
#include <ctype.h>
#include <locale.h>
#include <math.h>
#ifndef _WIN32 // there files.c has what of it is needed
#include <pthread.h>
#endif
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wctype.h>
#ifdef __APPLE__
#include <xlocale.h>
#endif

static uint32_t letter_at(const char *at) {
    const uint8_t *c = (const uint8_t *)at;
    int more = *c < 0xC0 ? 0 : *c < 0xE0 ? 1 : *c < 0xF0 ? 2 : 3;
    uint32_t u = more ? *c & (0x3Fu >> more) : *c;
    while (more-- && (*++c & 0xC0) == 0x80) u = u << 6 | (*c & 63);
    return u;
}

static size_t put_letter(char *to, uint32_t u) {
    if (!u || u > 0x10FFFF) return 0;
    if (u < 0x80) return to[0] = (char)u, 1;
    if (u < 0x800) return to[0] = (char)(0xC0 | u >> 6), to[1] = (char)(0x80 | (u & 63)), 2;
    if (u < 0x10000) return to[0] = (char)(0xE0 | u >> 12), to[1] = (char)(0x80 | (u >> 6 & 63)), to[2] = (char)(0x80 | (u & 63)), 3;
    return to[0] = (char)(0xF0 | u >> 18), to[1] = (char)(0x80 | (u >> 12 & 63)), to[2] = (char)(0x80 | (u >> 6 & 63)), to[3] = (char)(0x80 | (u & 63)), 4;
}

// Greek, Cyrillic, Arabic and Hindi letters with a mark, and the letters without it. Those that `other_letter` in search.blood has.
static uint32_t unmarked(uint32_t u) {
    static const uint16_t of[][2] = {
        {0x3AC, 0x3B1}, {0x3AD, 0x3B5}, {0x3AE, 0x3B7}, {0x3AF, 0x3B9}, {0x3CC, 0x3BF}, {0x3CD, 0x3C5}, {0x3CE, 0x3C9}, {0x390, 0x3B9}, {0x3CA, 0x3B9}, {0x3B0, 0x3C5}, {0x3CB, 0x3C5}, {0x3C2, 0x3C3}, {0xB5, 0x3BC},
        {0x439, 0x438}, {0x450, 0x435}, {0x451, 0x435}, {0x453, 0x433}, {0x457, 0x456}, {0x45C, 0x43A}, {0x45D, 0x438}, {0x45E, 0x443},
        {0x622, 0x627}, {0x623, 0x627}, {0x625, 0x627}, {0x671, 0x627}, {0x624, 0x648}, {0x626, 0x64A}, {0x649, 0x64A}, {0x629, 0x647},
        {0x958, 0x915}, {0x959, 0x916}, {0x95A, 0x917}, {0x95B, 0x91C}, {0x95C, 0x921}, {0x95D, 0x922}, {0x95E, 0x92B}, {0x95F, 0x92F},
    };
    for (size_t i = 0; i < sizeof of / sizeof *of; i++) if (of[i][0] == u) return of[i][1];
    return u;
}

static locale_t every_letter;
// What `unaccented` says of the letters up to Arabic, which whole texts are made of.
static uint16_t plain_letters[0x700];

static uint32_t unaccented(uint32_t u) {
    // macOS has the letter after the right one for Ύ and Ώ.
    if (u == 0x38E || u == 0x38F) u += 0x3F;
    return unmarked(every_letter ? (uint32_t)towlower_l((wint_t)u, every_letter) : u);
}

static void find_letters(void) {
    every_letter = newlocale(LC_CTYPE_MASK, "C.UTF-8", (locale_t)0);
    if (!every_letter) every_letter = newlocale(LC_CTYPE_MASK, "en_US.UTF-8", (locale_t)0);
    for (uint32_t u = 0; u < 0x700; u++) plain_letters[u] = (uint16_t)unaccented(u);
}

// Accents that stand apart from their letter, and marks that nobody sees.
static bool is_unseen(uint32_t u) {
    return (u >= 0x300 && u < 0x370) || u == 0xAD || u == 0x640 || (u >= 0x64B && u <= 0x655) || (u >= 0xE47 && u <= 0xE4C) || (u >= 0x900 && u < 0xD00 && u % 128 == 0x3C) || (u >= 0x200B && u <= 0x200F) || (u >= 0x202A && u <= 0x202E) || (u >= 0x2060 && u <= 0x2069) || u == 0xFE0F || u == 0xFEFF;
}

// The letter that `u` makes with the one before it, or 0. Names from a Mac have Korean syllables and Japanese voiced signs in parts.
static uint32_t joined(uint32_t before, uint32_t u) {
    if (u >= 0x1161 && u <= 0x1175 && before >= 0x1100 && before <= 0x1112) return 0xAC00 + ((before - 0x1100) * 21 + u - 0x1161) * 28;
    if (u >= 0x11A8 && u <= 0x11C2 && before >= 0xAC00 && before <= 0xD7A3 && (before - 0xAC00) % 28 == 0) return before + u - 0x11A7;
    if (before < 0x3046 || before > 0x30FD || (u != 0x3099 && u != 0x309A)) return 0;
    return u == 0x309A ? before + 2 : before == 0x3046 || before == 0x30A6 ? before + 0x4E : before + 1;
}

// `from` as it is compared: in small letters and without accents, as `plain` in search.blood has it.
static size_t fold(const char *from, char *to, size_t cap) {
    // From À on. What has no single letter of its own is a dot.
    static const char latin[] = "aaaaaa.ceeeeiiiidnooooo.ouuuuyt.aaaaaa.ceeeeiiiidnooooo.ouuuuyty"
                                "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiii..jjkkklllllll"
                                "lllnnnnnnnnnoooooo..rrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
    // From Ǎ to ȳ: those of Pinyin, Romanian and others.
    static const char later[] = "aaiioouuuuuuuuuu.aaaa..ggggkkoooo..j...gg..nnaa....aaaaeeeeiiiioooorrrruuuusstt..hh......aaeeooooooooyy";
    // From Ḁ on, with all that Vietnamese has.
    static const char more[] = "aabbbbbbccddddddddddeeeeeeeeeeffgghhhhhhhhhhiiiikkkkkkllllllllmmmmmmnnnnnnnnoooooooopppprrrrrrrrssssssssssttttttttuuuuuuuuuuvvvv"
                               "wwwwwwwwwwxxxxyyzzzzzzhtwy......aaaaaaaaaaaaaaaaaaaaaaaaeeeeeeeeeeeeeeeeiiiioooooooooooooooooooooooouuuuuuuuuuuuuuyyyyyyyy......";
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    bool ready = false;
    size_t n = 0, last_at = 0, last_end = 0;
    uint32_t last = 0;
    for (const uint8_t *c = (const uint8_t *)from; *c && n + 4 < cap;) {
        if (*c < 0x80) {
            to[n++] = (char)(*c >= 'A' && *c <= 'Z' ? *c | 32 : *c);
            c++;
            continue;
        }
        if (!ready) pthread_once(&once, find_letters), ready = true;
        uint32_t u = letter_at((const char *)c), whole = 0;
        if (u < 0x80) to[n++] = (char)*c; // no whole letter
        for (c++; (*c & 0xC0) == 0x80;) c++;
        if (u < 0x80) continue;
        // Greek, Cyrillic, Chinese and the like need none of this.
        if (!(u >= 0x370 && u < 0x600) && !(u > 0x309A && u < 0xD7A4)) {
            if (is_unseen(u)) continue;
            const char *two = u == 0xDF || u == 0x1E9E ? "ss" : u == 0xC6 || u == 0xE6 ? "ae" : u == 0x152 || u == 0x153 ? "oe" : u == 0x132 || u == 0x133 ? "ij" : NULL;
            if (two) {
                to[n++] = two[0], to[n++] = two[1];
                continue;
            }
            char one = u >= 0xC0 && u < 0x180 ? latin[u - 0xC0] : u >= 0x1CD && u <= 0x233 ? later[u - 0x1CD] : u >= 0x1E00 && u < 0x1F00 ? more[u - 0x1E00] : u == 0x1A0 || u == 0x1A1 ? 'o' : u == 0x1AF || u == 0x1B0 ? 'u'
                : u == 0xA0 || u == 0x202F ? ' ' : u == 0x2018 || u == 0x2019 ? '\'' : '.';
            if (one != '.') {
                to[n++] = one;
                continue;
            }
            whole = n && n == last_end ? joined(last, u) : 0;
        }
        if (whole) u = whole, n = last_at;
        else if (u < 0x700) u = plain_letters[u];
        else if (u < 0x2E80 || (u >= 0xA640 && u < 0xAC00) || u > 0xFAFF) u = unaccented(u);
        last = u, last_at = n;
        last_end = n += put_letter(to + n, u);
    }
    to[n] = 0;
    return n;
}

typedef struct { char all[256], text[256]; char *words[16]; size_t lens[16]; int count; size_t len; } Words;

static void split_words(Words *w, const char *query) {
    *w = (Words){};
    fold(query, w->text, sizeof w->text);
    char *rest = w->text;
    for (char *one; w->count < 16 && (one = strsep(&rest, " \t"));) {
        if (!*one) continue;
        w->words[w->count] = one;
        w->lens[w->count++] = strlen(one);
        snprintf(w->all + w->len, sizeof w->all - w->len, "%s%s", w->len ? " " : "", one);
        w->len += strlen(one) + (w->len > 0);
    }
}

// Chinese, Japanese and Thai have no spaces between words.
static bool is_unspaced(uint32_t u) { return (u >= 0xE00 && u < 0xF00) || (u >= 0x2E80 && u < 0xAC00) || (u >= 0xF900 && u < 0xFB00) || (u >= 0x20000 && u < 0x40000); }

static bool starts_word(const char *name, const char *at) {
    if (at == name) return true;
    if ((uint8_t)at[-1] < 0x80 && !isalnum((uint8_t)at[-1])) return true;
    if ((uint8_t)*at >= 0x80 && is_unspaced(letter_at(at))) return true;
    if ((uint8_t)at[-1] < 0x80) return false;
    const char *before = at - 1;
    while (before > name && ((uint8_t)*before & 0xC0) == 0x80) before--;
    uint32_t u = letter_at(before);
    // Quotation marks, dashes, arrows and other signs.
    return is_unspaced(u) || (u >= 0xA0 && u < 0xC0 && u != 0xAA && u != 0xB5 && u != 0xBA) || (u >= 0x2000 && u < 0x2C00);
}

static size_t letters_of(const char *text, size_t len) {
    size_t n = 0;
    for (size_t i = 0; i < len; i++) n += isalnum((uint8_t)text[i]) || (uint8_t)text[i] >= 0x80;
    return n;
}

// "folder taxes" and "taxes folder" ask for a folder, unless a name has that word itself. Whether `query` does, with `w` the rest.
static bool asks_folder(Words *w, const char *query) {
    split_words(w, query);
    int last = w->count - 1;
    if (last < 1) return false;
    bool first = !strcmp(w->words[0], "folder") || !strcmp(w->words[0], "folders");
    if (!first && strcmp(w->words[last], "folder") && strcmp(w->words[last], "folders")) return false;
    if (first) memmove(w->all, w->all + w->lens[0] + 1, w->len - w->lens[0]);
    w->len -= w->lens[first ? 0 : last] + 1;
    w->all[w->len] = 0;
    if (first) memmove(w->words, w->words + 1, (size_t)last * sizeof *w->words), memmove(w->lens, w->lens + 1, (size_t)last * sizeof *w->lens);
    w->count = last;
    return true;
}

// How well a folded name fits: whole, whole but for its signs, from its start, from the start of a word, or anywhere. Below 0 it does not.
static double fit_name(const char *name, const Words *w) {
    double sum = 0;
    size_t letters = 0;
    bool starts = true;
    for (int i = 0; i < w->count; i++) {
        const char *at = strstr(name, w->words[i]);
        if (!at) return -1;
        // One further on may start a word.
        for (const char *next = at; next && !starts_word(name, at); next = strstr(next + 1, w->words[i])) if (starts_word(name, next)) at = next;
        bool start = starts_word(name, at);
        // A letter or two is in nearly every name.
        if (!start && w->lens[i] < 3) return -1;
        sum += at == name ? 3 : start ? 2 : 1;
        letters += letters_of(w->words[i], w->lens[i]);
        starts = starts && start;
    }
    const char *dot = strrchr(name, '.');
    size_t len = strlen(name), bare = dot && dot != name ? (size_t)(dot - name) : len;
    if (starts && len >= w->len && !strncmp(name, w->all, w->len) && (w->len == bare || w->len == len)) return 7.5;
    // Whole, whatever signs stand between the words.
    if (starts && letters && (letters == letters_of(name, bare) || letters == letters_of(name, len))) return 6;
    return sum / w->count + 0.5 * fmin(1, (double)w->len / (double)(bare ? bare : 1));
}
