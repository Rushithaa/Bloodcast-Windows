// Checks native/linux/liquid.c, the swing of the glass on Linux. It needs nothing of Linux.
#include "../../native/linux/liquid.h"
#include <math.h>
#include <stdio.h>

#define MS 1000000ull
static int failed;
static void check(bool ok, const char *what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what); failed += !ok; }

// Runs it until it rests. Returns after how many milliseconds, and the least and the most that was missing.
static int rests(uint64_t from, float *least, float *most, float *last) {
    *least = *most = *last = 0;
    for (int ms = 0; ms < 10000; ms += 16) {
        float swing = 0;
        if (!bloodcast_liquid_step(from + ms * MS, &swing)) return ms;
        *least = fminf(*least, swing), *most = fmaxf(*most, swing), *last = swing;
    }
    return 10000;
}

int main(void) {
    const uint64_t t = 5000 * MS;
    float swing = 7, least, most, last;
    check(!bloodcast_liquid_step(t, &swing) && swing == 7, "on Linux: still as long as nobody pushes");
    bloodcast_liquid_push(0.001f, t);
    check(!bloodcast_liquid_swings(), "on Linux: and when it is hardly touched");
    bloodcast_liquid_push(1, t);
    int took = rests(t, &least, &most, &last);
    check(fabsf(most - 0.63f) < 0.001f && least < -0.1f && least > -most, "on Linux: a push takes most of the bend, which then swings back past its place");
    check(took > 1000 && took < 2500 && last == 0 && !bloodcast_liquid_swings(), "on Linux: it comes to rest exactly where it was, in about two seconds");
    bloodcast_liquid_push(-1, t + 9000 * MS);
    rests(t + 9000 * MS, &least, &most, &last);
    check(fabsf(least + 0.63f) < 0.001f, "on Linux: the other way it bends further");
    for (int i = 0; i < 60; i++) bloodcast_liquid_push(0.5f, t + (20000 + i * 16) * MS);
    bloodcast_liquid_step(t + (20000 + 59 * 16) * MS, &swing);
    check(swing > 0.63f && swing <= 0.9f, "on Linux: pushes add up, and never take all of the bend");
    bloodcast_liquid_end();
    check(!bloodcast_liquid_step(t + 21000 * MS, &swing), "on Linux: it is still once the search is closed");
    return failed;
}
