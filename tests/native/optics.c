// Checks native/linux/glass.c, the numbers that glass on Linux is drawn with. It needs nothing of Linux.
#include "../../native/linux/glass.h"
#include <stdio.h>
#include <string.h>

static int failed;
static void check(bool ok, const char *what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what); failed += !ok; }
static bool same(Optics a, Optics b) { return memcmp(&a, &b, sizeof a) == 0; }

int main(void) {
    for (int light = 0; light < 2; light++) {
        const BloodcastLook front = {.light = light, .settings = true, .clear = true};
        BloodcastLook back = front, search = front, plain = front;
        back.rests = true;
        search.settings = false;
        const Optics now = bloodcast_pane_of(&front), rests = bloodcast_pane_of(&back);
        check(rests.soft > 5 * now.soft && rests.white < now.white, "on Linux: behind another window the glass of Settings is soft and dull, as on a Mac");
        check(rests.bend == now.bend && rests.bevel == now.bevel, "on Linux: and bends as far as before");
        check(same(bloodcast_pane_of(&search), now), "on Linux: Settings has the glass of the search");
        search.rests = true;
        check(same(bloodcast_pane_of(&search), now), "on Linux: which stays clear without the keyboard");
        check(same(bloodcast_glass_of(&back, GLASS_LENS), bloodcast_glass_of(&front, GLASS_LENS)), "on Linux: a held knob is the same everywhere");
        check(!same(bloodcast_glass_of(&back, GLASS_REGULAR), bloodcast_glass_of(&front, GLASS_REGULAR)), "on Linux: what stands on it goes dull too");
        plain.more_contrast = true;
        check(bloodcast_pane_of(&plain).spill < 0, "on Linux: nothing shows through with more contrast");
        plain.rests = true;
        check(bloodcast_pane_of(&plain).spill < 0, "on Linux: nor behind another window");
    }
    const BloodcastLook dark = {.settings = true}, light = {.light = true, .settings = true};
    const Optics night = bloodcast_glass_of(&dark, GLASS_LENS), day = bloodcast_glass_of(&light, GLASS_LENS);
    check(night.line > 0 && night.line == day.line && night.glow == day.glow && night.haze == day.haze, "on Linux: the edge of a held knob is the same in the dark and in the light");
    check(day.haze < 0.1f, "on Linux: and what is under it is not darkened");
    check(bloodcast_glass_of(&dark, GLASS_CLEAR).haze < 1, "on Linux: words behind clear glass keep some of their edges");
    return failed;
}
