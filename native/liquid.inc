// The glass of a window, the same on both systems: its shade, how it bends what is behind it like water, and how it swings.
// This is the only place with these numbers.

// How far it bends, and over how many points from the edge. Wider than this shows a crease in the corners.
#define LIQUID_BEND 150.0f
#define LIQUID_WIDE 48.0f
// How much of the bend goes when it is pushed hard, how much of that one push takes, and the spring that brings it back.
#define LIQUID_GIVE 0.9f
#define LIQUID_TAKES 0.7f
#define LIQUID_STIFF 70.0f
#define LIQUID_DAMP 5.0f
// Many small pushes, as a scroll sends them, add up while they follow each other: how fast one is forgotten, for each second.
#define LIQUID_FORGETS 5.0f
// How hard a point of scrolling pushes it, and a point that the window is dragged.
#define LIQUID_BY_SCROLL 0.02f
#define LIQUID_BY_DRAG 0.012f

// The shade in the dark and in the light, and over how many points at the bottom it thins out.
#define LIQUID_SHADES { { 0.016f, 0.012f, 0.014f }, { 0.972f, 0.968f, 0.972f } }
#define LIQUID_THINS 200.0f
