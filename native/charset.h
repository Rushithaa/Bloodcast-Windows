// Which letters a site writes with, for one that does not say it in UTF-8. Both systems use this, each with its own way to turn them into it.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#ifndef _WIN32
#include <strings.h>
#endif

static bool is_utf8(const unsigned char *b, size_t len) {
    for (size_t i = 0; i < len;) {
        size_t more = b[i] < 0x80 ? 0 : b[i] >= 0xC2 && b[i] < 0xE0 ? 1 : b[i] >= 0xE0 && b[i] < 0xF0 ? 2 : b[i] >= 0xF0 && b[i] < 0xF5 ? 3 : 9;
        if (more > len - i - 1) return false;
        for (size_t k = 1; k <= more; k++) if ((b[i + k] & 0xC0) != 0x80) return false;
        i += more + 1;
    }
    return true;
}

// The name behind `charset=` or `encoding=` in the first of `text`, such as `iso-8859-15`. Returns whether there is one.
__attribute__((unused)) static bool charset_in(const char *text, size_t len, char name[40]) {
    if (len > 2048) len = 2048;
    for (size_t i = 0; i + 9 < len; i++) {
        size_t word = !strncasecmp(text + i, "charset=", 8) ? 8 : !strncasecmp(text + i, "encoding=", 9) ? 9 : 0;
        if (!word) continue;
        i += word;
        if (i < len && (text[i] == '"' || text[i] == '\'')) i++;
        size_t n = 0;
        while (i < len && n < 39 && (text[i] == '-' || text[i] == '_' || (text[i] >= '0' && text[i] <= '9') || ((text[i] | 32) >= 'a' && (text[i] | 32) <= 'z'))) name[n++] = text[i++];
        name[n] = 0;
        // Browsers read it as the larger one that Windows has, and so do people who write it.
        if (!strcasecmp(name, "iso-8859-1") || !strcasecmp(name, "latin1") || !strcasecmp(name, "us-ascii")) strcpy(name, "windows-1252");
        return n > 0;
    }
    return false;
}

// Whether something of this kind is a text at all, and not a picture that has the word in it by chance.
__attribute__((unused)) static bool is_textual(const char *type) {
    return !strncasecmp(type, "text/", 5) || strcasestr(type, "xml") || strcasestr(type, "json") || strcasestr(type, "javascript");
}
