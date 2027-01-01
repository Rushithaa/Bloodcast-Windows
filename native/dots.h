// Whether there is room for a picture once it is unpacked: a small file can say that it is larger than the memory. Both systems include this.
#pragma once
#include <stdbool.h>

// `depth` is how many bits each color of a dot has. The largest cameras stay below this, and it takes at most half a GB.
static inline bool dots_fit(double wide, double high, int depth) { return wide > 0 && high > 0 && wide * high * (depth > 8 ? (depth + 7) / 8 : 1) <= 120e6; }
