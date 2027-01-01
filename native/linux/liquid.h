// How the glass of a window swings when it is scrolled or moved, as in native/mac/liquid.m. Times are those of
// `bloodcast_now_ns`.
#pragma once
#include "../liquid.inc"
#include <stdbool.h>
#include <stdint.h>

// Pushes it by a share of how far it gives at most. Below 0 it bends further for a moment, above 0 less.
void bloodcast_liquid_push(float by, uint64_t now);
// Puts how much of the bend is missing now in `swing`, and returns whether that is news. 0 is at rest.
bool bloodcast_liquid_step(uint64_t now, float *swing);
bool bloodcast_liquid_swings(void);
void bloodcast_liquid_end(void);
