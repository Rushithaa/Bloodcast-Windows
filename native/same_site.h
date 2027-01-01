// Whether a site that moved something is still the one that was asked. Both systems include this.
#pragma once
#include <stdbool.h>
#include <string.h>
#ifndef _WIN32
#include <strings.h>
#endif

// An extension is led on so often by one question.
enum { MOST_MOVES = 5 };

// How long the name in the address is, with its port, or 0 for one that anyone could read in another way.
static size_t site_name(const char *at) {
    size_t n = strspn(at, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-:[]");
    return !at[n] || strchr("/?#", at[n]) ? n : 0;
}

// Whether `to` is on the same host as `from`, at the same port and in the same way: what was meant for one is told to no other, not even
// to a part of it, and encryption stays.
static bool same_site(const char *from, const char *to) {
    bool open = !strncasecmp(from, "http://", 7);
    const char *kind = open ? "http://" : "https://", *port = open ? ":80" : ":443";
    size_t skip = strlen(kind), usual = strlen(port);
    if (strncasecmp(from, kind, skip) || strncasecmp(to, kind, skip)) return false;
    from += skip, to += skip;
    size_t a = site_name(from), b = site_name(to);
    if (a > usual && !strncmp(from + a - usual, port, usual)) a -= usual;
    if (b > usual && !strncmp(to + b - usual, port, usual)) b -= usual;
    return a && a == b && !strncasecmp(from, to, a);
}
