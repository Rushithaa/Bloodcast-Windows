// Where the guide to a permission floats over the window of System Settings, and which step it shows. Everything is counted
// from the bottom, as macOS counts windows.
#pragma once
#include <math.h>
#include <stdbool.h>

// What Bloodcast asks for, as in `Native.allow`.
enum { ALLOW_PASTE = 1, ALLOW_DISK, ALLOW_LOGIN, ALLOW_CLIPBOARD };

// The steps. Only the first and the last are there for every permission.
enum { STEP_PAGE, STEP_MENU, STEP_SHEET, STEP_APPS, STEP_OKS, STEP_LAST, STEP_PASSWORD, STEP_DONE, STEPS };

typedef struct { double x, y, w, h; } AllowBox;

#define ALLOW_WIDE 400.0
#define ALLOW_HIGH 182.0
#define ALLOW_EDGE 12.0
// So much of their window it may cover before it goes to its side. The + that has to be clicked is near the lower edge.
#define ALLOW_COVERS 64.0
// So many times macOS wants to hear OK before an app may control everything.
#define ALLOW_OKS 5

static inline bool allow_overlap(AllowBox a, AllowBox b) { return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; }
static inline double allow_within(double at, double from, double to) { return to < from ? from : fmin(to, fmax(from, at)); }

// In the middle below their window `s`, whatever size that has, and never off the screen `room`. Without room there it goes to
// the side with more of it, and as the last resort lies over the lower edge. A question that macOS lays over that window,
// `sheet`, stays free as well. Without one it is empty.
static inline AllowBox allow_at(AllowBox s, AllowBox sheet, AllowBox room) {
    const double low = room.y + ALLOW_EDGE, high = room.y + room.h - ALLOW_EDGE - ALLOW_HIGH;
    const double first = room.x + ALLOW_EDGE, last = room.x + room.w - ALLOW_EDGE - ALLOW_WIDE;
    const double end = sheet.w > 0 ? fmin(s.y, sheet.y) : s.y, below = end - ALLOW_EDGE - ALLOW_HIGH;
    const double before = s.x - ALLOW_EDGE - ALLOW_WIDE, after = s.x + s.w + ALLOW_EDGE;
    AllowBox b = {allow_within(s.x + (s.w - ALLOW_WIDE) / 2, first, last), allow_within(below, low, high), ALLOW_WIDE, ALLOW_HIGH};
    if (b.y - below <= (sheet.w > 0 ? 0 : ALLOW_COVERS) || (before < first && after > last)) return b;
    b.x = after <= last && (before < first || last - after >= before - first) ? after : before;
    b.y = allow_within(s.y + (s.h - ALLOW_HIGH) / 2, low, high);
    return b;
}

// What is seen of System Settings tells the step, for macOS lets nobody look into its windows without this permission.
// Its sheets differ in size: the password is asked for in one 260 wide, apps are chosen in one of 460, and the question how far
// it goes has 540. That one grows to more than twice its height when it lists all that has to be agreed to. `oks` were by now.
static inline int allow_step(bool by_hand, bool allowed, bool password, AllowBox sheet, bool menu, int oks) {
    if (allowed) return STEP_DONE;
    if (password || (by_hand && sheet.w > 0 && sheet.w < 360)) return STEP_PASSWORD;
    if (!by_hand) return STEP_PAGE;
    if (sheet.w <= 0) return menu ? STEP_MENU : STEP_PAGE;
    if (sheet.w < 500) return STEP_APPS;
    return sheet.h < 500 ? STEP_SHEET : oks < ALLOW_OKS ? STEP_OKS : STEP_LAST;
}

// The buttons on that list that were clicked. A second click takes the first one back. macOS tells every app where the
// pointer is when it clicks, and they are all in one column at the side.
typedef struct { int before, n; double at[ALLOW_OKS]; } AllowOks;
static inline int allow_oks(const AllowOks *o) { return o->before + o->n; }
static inline bool allow_click(AllowOks *o, AllowBox sheet, double x, double y) {
    const double in = fmin(x - sheet.x, sheet.x + sheet.w - x), up = y - sheet.y;
    if (in < 24 || in > 110 || up < 74 || up > sheet.h - 150) return false;
    for (int i = 0; i < o->n; i++) if (fabs(o->at[i] - up) < 26) { o->at[i] = o->at[--o->n]; return true; }
    if (allow_oks(o) >= ALLOW_OKS) return false;
    o->at[o->n++] = up;
    return true;
}
// On a small screen the list scrolls, and then none of them is where it was.
static inline void allow_scrolled(AllowOks *o) { o->before += o->n, o->n = 0; }

typedef struct { double is, speed; } AllowSpring;
static inline void allow_spring(AllowSpring *s, double to, double stiff, double damp, double dt) {
    // Small steps, or a late picture would throw it across the screen.
    for (double left = fmin(dt, 0.1); left > 0; left -= 0.004) {
        const double d = fmin(left, 0.004);
        s->speed += ((to - s->is) * stiff - s->speed * damp) * d;
        s->is += s->speed * d;
    }
}
static inline bool allow_rests(const AllowSpring *s, double to, double within) { return fabs(s->is - to) < within && fabs(s->speed) < within * 20; }
