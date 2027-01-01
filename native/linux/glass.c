#include "glass.h"
#include "../liquid.inc"

// Black, white, the ceilings, the bevel and the bend follow what the system's own glass filter is set to, the lines and
// the glow what they measure on a Mac.
static const Optics GLASS[2][GLASS_KINDS] = {
    { // dark
        [GLASS_REGULAR] = {0.125f, 1.103f, 1.29f, 0.0f, 0.615f, 0.38f, 8.0f, 0.5f, 0.25f, 0.50f, 0.60f, 0.14f, 0.085f, 0.56f, 16.0f, 0.075f, {0.185f, 0.178f, 0.183f, 1.0f}},
        [GLASS_CLEAR] = {0.125f, 1.083f, 1.062f, 0.0f, 0.996f, 0.996f, 0.75f, 0.76f, 0.36f, 0.65f, 0.0f, 1.0f, 0.35f, 0.50f, 16.0f, 0.0f, {0.240f, 0.235f, 0.240f, 1.0f}},
        [GLASS_LENS] = {0.0f, 1.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.045f, 0.25f, -0.29f, 0.0f, 0.36f, 0.22f, 0.0f, 9.0f, 0.07f, {0.880f, 0.880f, 0.880f, 1.0f}},
    },
    { // light
        [GLASS_REGULAR] = {0.415f, 1.03f, 1.178f, 0.185f, 0.930f, 0.976f, 8.0f, 0.5f, 0.25f, 0.50f, 0.60f, 0.38f, 0.20f, 0.48f, 16.0f, 0.05f, {0.975f, 0.975f, 0.980f, 1.0f}},
        [GLASS_CLEAR] = {0.125f, 1.083f, 1.062f, 0.0f, 0.996f, 0.996f, 0.75f, 0.76f, 0.36f, 0.65f, 0.0f, 1.0f, 0.35f, 0.50f, 16.0f, 0.0f, {0.930f, 0.930f, 0.935f, 1.0f}},
        [GLASS_LENS] = {0.0f, 1.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.045f, 0.25f, -0.29f, 0.0f, 0.36f, 0.22f, 0.0f, 9.0f, 0.07f, {1.0f, 1.0f, 1.0f, 1.0f}},
    },
};

// The same while another window has the keyboard: flat, with a thin dark line around, as measured on a Mac. No lens is held then.
static const Optics RESTS[2][GLASS_LENS] = {
    { // dark
        [GLASS_REGULAR] = {0.083f, 1.105f, 1.32f, 0.0f, 0.612f, 0.379f, 8.0f, 0.5f, 0.25f, 0.50f, 0.60f, 0.0f, 0.0f, -0.52f, 14.0f, 0.0f, {0.185f, 0.178f, 0.183f, 1.0f}},
        [GLASS_CLEAR] = {0.097f, 0.81f, 0.95f, 0.0f, 1.0f, 1.0f, 10.0f, 1.0f, 0.36f, 0.65f, 0.0f, 0.0f, 0.0f, -0.50f, 16.0f, 0.0f, {0.240f, 0.235f, 0.240f, 1.0f}},
    },
    { // light
        [GLASS_REGULAR] = {0.437f, 0.979f, 1.119f, 0.141f, 0.908f, 0.908f, 8.0f, 0.5f, 0.25f, 0.50f, 0.60f, 0.0f, 0.0f, -0.34f, 16.0f, 0.0f, {0.975f, 0.975f, 0.980f, 1.0f}},
        [GLASS_CLEAR] = {0.279f, 0.956f, 0.901f, 0.0f, 1.0f, 1.0f, 10.0f, 1.0f, 0.36f, 0.65f, 0.0f, 0.0f, 0.0f, -0.50f, 16.0f, 0.0f, {0.930f, 0.930f, 0.935f, 1.0f}},
    },
};

Optics bloodcast_glass_of(const BloodcastLook *l, GlassKind kind) {
    Optics o = l->settings && l->rests && kind < GLASS_LENS ? RESTS[l->light][kind] : GLASS[l->light][kind];
    if (l->more_contrast) {
        // Nothing shows through, and a line goes all around, dark on light: `spill` and `line` below 0 ask for that.
        o.spill = -1.0f;
        o.glow = o.side = 0.0f;
        o.line = l->light ? -0.55f : 0.6f;
    }
    return o;
}

// The glass of a whole window, the same for the search and for Settings.
Optics bloodcast_pane_of(const BloodcastLook *l) {
    Optics o = bloodcast_glass_of(l, l->clear ? GLASS_CLEAR : GLASS_REGULAR);
    o.glow = l->light ? 3.0f : 1.65f;
    if (l->more_contrast) return o;
    o.line = l->light ? 0.17f : 0.10f;
    // It bends like water, as on a Mac.
    o.bevel = -LIQUID_WIDE;
    o.bend = LIQUID_BEND * (1.0f - l->swing);
    return o;
}
