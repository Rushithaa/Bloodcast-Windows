// Reading the JSON that other programs print.
#pragma once
#include "../utf8.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// JSON is read in place. A value is a pointer to its first letter, and NULL stands for one that is not there.
static inline const char *space(const char *p) { while (*p && strchr(" \t\r\n,:", *p)) p++; return p; }

static inline const char *skip(const char *p) {
    int depth = 0;
    do {
        p = space(p);
        if (!*p) return p;
        if (*p == '"') {
            for (p++; *p && *p != '"'; p++) if (*p == '\\' && p[1]) p++;
            if (*p) p++;
        } else if (*p == '{' || *p == '[') { depth++; p++; }
        else if (*p == '}' || *p == ']') { depth--; p++; }
        else while (*p && !strchr(" \t\r\n,:{}[]", *p)) p++;
    } while (depth > 0);
    return p;
}

static inline const char *get(const char *p, const char *key) {
    if (!p || *p != '{') return NULL;
    size_t n = strlen(key);
    for (p = space(p + 1); *p == '"'; p = space(skip(p))) {
        const char *name = p + 1, *value = space(skip(p));
        if (!strncmp(name, key, n) && name[n] == '"') return *value && !!strncmp(value, "null", 4) ? value : NULL;
        p = value;
    }
    return NULL;
}

// The first value of a list, and the one after another.
static inline const char *first(const char *p) { return p && *p == '[' && *(p = space(p + 1)) != ']' && *p ? p : NULL; }
static inline const char *after(const char *p) { return *(p = space(skip(p))) != ']' && *p ? p : NULL; }

static inline int64_t number(const char *p) { return p ? (int64_t)strtod(p, NULL) : 0; }
static inline bool is_true(const char *p) { return p && (*p == 't' || (*p >= '1' && *p <= '9')); }

static inline void utf8(unsigned c, char **out, const char *end) {
    char b[4];
    size_t n = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    if (n == 1) b[0] = (char)c;
    else {
        for (size_t i = n; --i; c >>= 6) b[i] = (char)(0x80 | (c & 63));
        b[0] = (char)((0xF00 >> n & 0xFF) | c);
    }
    if ((size_t)(end - *out) > n) { memcpy(*out, b, n); *out += n; }
}

static inline void text(const char *p, char *out, size_t cap) {
    char *begin = out;
    const char *end = out + cap;
    if (p && *p == '"') for (p++; *p && *p != '"'; p++) {
        if (*p != '\\' || !p[1]) { if (end - out > 1) *out++ = *p; continue; }
        unsigned c = 0, low = 0;
        if (*++p != 'u') { utf8(*p == 'n' || *p == 't' || *p == 'r' || *p == 'b' || *p == 'f' ? ' ' : (unsigned char)*p, &out, end); continue; }
        if (sscanf(p + 1, "%4x", &c) != 1) break;
        p += strnlen(p + 1, 4);
        if (c >= 0xD800 && c < 0xDC00 && p[1] == '\\' && p[2] == 'u' && sscanf(p + 3, "%4x", &low) == 1) { c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00); p += 2 + strnlen(p + 3, 4); }
        utf8(c, &out, end);
    }
    utf8_end(begin, (size_t)(out - begin));
}
