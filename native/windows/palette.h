// What the files behind the palette's window share: palette.c, opening.c, films.c and guides.c.
#pragma once
#include "host.h"

/// How the list fades at both ends, in points, as Blood told it last.
typedef struct { float head, top, gone, whole; } PaletteFade;
extern PaletteFade bc_palette_fade;
/// Whether Bloodcast lays itself out from the right now.
bool bc_palette_turned(void);
/// Pixels to a point where `window` is.
float bc_scale_of(HWND window);

/// The opening covers the screen until this is NULL again.
HWND bc_opening_stage(void);
/// The palette goes back to where it belongs among other windows, now that the opening is gone.
void bc_palette_level(void);

/// The films go along with the palette, and end with it.
void bc_films_follow(void);
void bc_films_hide(void);
/// The name of a film of ours and of its release, or false. Nothing else may be fetched because of the notes.
bool bc_film_name(const char *url, char name[88], char release[88]);

/// The tray icon's menu belongs to another file. These are weak in palette.c, and answer 0 until that has its own.
uint64_t bc_tray_press(uint64_t row);
uint64_t bc_tray_state(void);
