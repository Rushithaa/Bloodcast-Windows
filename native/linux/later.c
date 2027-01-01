// What Linux has no answer for yet, or never will.
#include "host.h"
// Icons are kept on disk here by what makes them, see icons.c.
uint64_t bloodcast_icon_kept(const uint8_t *how, size_t how_len, const uint8_t *name, size_t name_len, uint8_t *out, size_t cap) { (void)how; (void)how_len; (void)name; (void)name_len; (void)out; (void)cap; return 0; }
void bloodcast_icon_keep(const uint8_t *how, size_t how_len, const uint8_t *name, size_t name_len, const uint8_t *px, size_t len) { (void)how; (void)how_len; (void)name; (void)name_len; (void)px; (void)len; }
void bloodcast_icons_made(const uint8_t *lines, size_t len) { (void)lines; (void)len; }
uint64_t bloodcast_icons_asked(uint8_t *out, size_t cap) { (void)out; (void)cap; return 0; }
void bloodcast_begin(void) {}
// `bloodcast_draw_icon` never waits here, so asking for them one after another has all of them made at once already.
void bloodcast_icon_ahead(float box, float scale, const uint8_t *name, size_t name_len) { (void)box; (void)scale; (void)name; (void)name_len; }
void bloodcast_forget_icons(void) {}
void bloodcast_leave(void) {}
void bloodcast_has_keys(void) {}
void bloodcast_settings_aside(void) {}
void bloodcast_settings_back(void) {}
void bloodcast_right_press(float x, float y, uint64_t control) { (void)x; (void)y; (void)control; }
uint64_t bloodcast_menu_press(uint64_t row) { (void)row; return 0; }
uint64_t bloodcast_menu_state(void) { return 0; }
void bloodcast_form_open(const uint8_t *text, size_t text_len) { (void)text; (void)text_len; }
void bloodcast_form_show(const uint8_t *text, size_t text_len) { (void)text; (void)text_len; }
void bloodcast_form_close(void) {}
void bloodcast_form_choose_app(void) {}
uint64_t bloodcast_form_press(const uint8_t *name, size_t name_len) { (void)name; (void)name_len; return 0; }
void bloodcast_form_key(uint64_t ch, uint64_t code, uint64_t mods) { (void)ch; (void)code; (void)mods; }
uint64_t bloodcast_form_state(void) { return 0; }
float bloodcast_form_room(uint64_t side) { (void)side; return 0; }
void bloodcast_look(const uint8_t *path, size_t path_len) { (void)path; (void)path_len; }
uint64_t bloodcast_looking(void) { return 0; }
// Nothing can be dragged out of the search yet, see loads.blood.
void bloodcast_drag_near(const uint8_t *paths, size_t len, uint64_t picture, uint64_t pictured) { (void)paths; (void)len; (void)picture; (void)pictured; }
uint64_t bloodcast_drag_out(uint64_t kind, uint64_t picture, const uint8_t *what, size_t what_len, const uint8_t *name, size_t name_len, const float *box, size_t count) { (void)kind; (void)picture; (void)what; (void)what_len; (void)name; (void)name_len; (void)box; (void)count; return 0; }
uint64_t bloodcast_drag_end(void) { return 0; }
void bloodcast_drag_finish(void) {}
// An app is no bundle here that could go to the Trash, see trash.blood.
uint64_t bloodcast_quit_there(const uint8_t *path, size_t len) { (void)path; (void)len; return 0; }
uint64_t bloodcast_lock_screen(void) { return 0; }
// The pages of a Linux desktop's settings say what is on them in their own files, see sources_linux.blood.
uint64_t bloodcast_places(const uint8_t *pages, size_t len, uint8_t *out, size_t cap) { (void)pages; (void)len; (void)out; (void)cap; return 0; }
// Every app has a file that says where it is, see sources_linux.blood.
void bloodcast_look_for_apps(void) {}
void bloodcast_own_list(uint64_t on) { (void)on; }
uint64_t bloodcast_apps_found(uint8_t *out, size_t cap) { (void)out; (void)cap; return 0; }
void bloodcast_step_aside(void) {}
void bloodcast_allow(uint64_t what) { (void)what; }
uint64_t bloodcast_menus_read(void) { return 0; }
uint64_t bloodcast_menus_found(uint8_t *out, size_t out_len) { (void)out; (void)out_len; return 0; }
void bloodcast_menus_drop(void) {}
uint64_t bloodcast_menus_choose(uint64_t id, const uint8_t *sorry, size_t sorry_len) { (void)id; (void)sorry; (void)sorry_len; return 0; }
uint64_t bloodcast_photograph(uint64_t settings, const uint8_t *path, size_t path_len) { (void)settings; (void)path; (void)path_len; return 0; }
uint64_t bloodcast_input_sources(uint8_t *out, size_t cap) { (void)out; (void)cap; return 0; }
void bloodcast_prepare_input(const uint8_t *bytes, size_t length) { (void)bytes; (void)length; }
void bloodcast_focus_input(void) {}
// Bloodcast draws its own here.
uint64_t bloodcast_switches(const uint8_t *lines, size_t len, const float *rects, size_t count) { (void)lines; (void)len; (void)rects; (void)count; return 0; }
uint64_t bloodcast_switch_event(uint8_t *out, size_t cap) { (void)out; (void)cap; return 0; }
void bloodcast_restore_input(void) {}
void bloodcast_recover_input(void) {}
