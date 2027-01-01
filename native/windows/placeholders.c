// Stands in for what native/windows does not answer yet. Each one is weak: the real function in another file replaces it.
#include <stddef.h>
#include <stdint.h>
#define WEAK __attribute__((weak))

WEAK void bloodcast_turn(void) { }
WEAK void bloodcast_offscreen_turn(void) { }
WEAK void bloodcast_rest(uint64_t rest) { }
WEAK uint64_t bloodcast_input_sources(uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_prepare_input(const uint8_t *name, size_t name_len) { }
WEAK void bloodcast_focus_input(void) { }
WEAK void bloodcast_restore_input(void) { }
WEAK void bloodcast_recover_input(void) { }
WEAK void bloodcast_arrive(void) { }
WEAK void bloodcast_leave(void) { }
WEAK void bloodcast_has_keys(void) { }
WEAK uint64_t bloodcast_keys_went(void) { return 0; }
WEAK void bloodcast_settings_aside(void) { }
WEAK void bloodcast_settings_back(void) { }
WEAK uint64_t bloodcast_less_motion(void) { return 0; }
WEAK uint64_t bloodcast_more_contrast(void) { return 0; }
WEAK void bloodcast_announce(const uint8_t *text, size_t text_len) { }
WEAK void bloodcast_start(void) { }
WEAK uint64_t bloodcast_busy(void) { return 0; }
WEAK uint64_t bloodcast_renew(const uint8_t *keep, size_t keep_len) { return 0; }
WEAK uint64_t bloodcast_renewed(void) { return 0; }
WEAK uint64_t bloodcast_carried(uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_reopened(void) { return 0; }
WEAK uint64_t bloodcast_wanted(uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_watch_key(uint64_t id, uint64_t code, uint64_t mods) { return 0; }
WEAK uint64_t bloodcast_pressed_key(void) { return 0; }
WEAK void bloodcast_drop_keys(void) { }
WEAK void bloodcast_palette_tall(float tall) { }
WEAK uint64_t bloodcast_glass_sync(float scrim_alpha, float fade_h, const float *edge, size_t edge_len, const float *rects, size_t rects_len) { return 0; }
WEAK void bloodcast_turn_frame(uint64_t window, float width, const float *fields, size_t fields_len, const void *quads, size_t quads_len, const void *tris, size_t tris_len, const void *runs, size_t runs_len, const void *strokes, size_t strokes_len, const void *images, size_t images_len, const void *clips, size_t clips_len) { }
WEAK void bloodcast_turn_back(void) { }
WEAK uint64_t bloodcast_set_menus(const uint8_t *app, size_t app_len, const uint8_t *help, size_t help_len, const uint8_t *icon, size_t icon_len) { return 0; }
WEAK uint64_t bloodcast_menu_icon(uint64_t show) { return 0; }
WEAK uint64_t bloodcast_menu_choice(void) { return 0; }
WEAK void bloodcast_ask_latest(const uint8_t *url, size_t url_len) { }
WEAK int64_t bloodcast_latest(uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_ask_rates(const uint8_t *url, size_t url_len) { }
WEAK int64_t bloodcast_rates(uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_market_begin(const uint8_t *place, size_t place_len, const uint8_t *home, size_t home_len, const uint8_t *recipe, size_t recipe_len, uint64_t expected, uint64_t change) { return 0; }
WEAK uint64_t bloodcast_market_trash(const uint8_t *home, size_t home_len, const uint8_t *id, size_t id_len) { return 0; }
WEAK uint64_t bloodcast_market_defer(void) { return 0; }
WEAK int64_t bloodcast_market_size(void) { return 0; }
WEAK uint64_t bloodcast_market_share(void) { return 0; }
WEAK uint64_t bloodcast_market_catalog(void) { return 0; }
WEAK int64_t bloodcast_market_finish(uint64_t keep) { return 0; }
WEAK void bloodcast_ask_log(const uint8_t *url, size_t url_len) { }
WEAK int64_t bloodcast_log_size(void) { return 0; }
WEAK uint64_t bloodcast_log(uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_shipped_log(uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_film_known(const uint8_t *url, size_t url_len) { return 0; }
WEAK uint64_t bloodcast_films(const uint8_t *urls, size_t urls_len, const float *rects, size_t rects_len) { return 0; }
WEAK void bloodcast_films_go(uint64_t window) { }
WEAK uint64_t bloodcast_switches(const uint8_t *lines, size_t lines_len, const float *rects, size_t rects_len) { return 0; }
WEAK uint64_t bloodcast_switch_event(uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_film_press(const uint8_t *url, size_t url_len) { }
WEAK int64_t bloodcast_right_click(void) { return 0; }
WEAK uint64_t bloodcast_holds_command(void) { return 0; }
WEAK void bloodcast_nudge(void) { }
WEAK uint64_t bloodcast_grab_palette(void) { return 0; }
WEAK uint64_t bloodcast_holds_palette(void) { return 0; }
WEAK void bloodcast_drag_near(const uint8_t *paths, size_t paths_len, uint64_t picture, uint64_t pictured) { }
WEAK uint64_t bloodcast_drag_out(uint64_t kind, uint64_t picture, const uint8_t *what, size_t what_len, const uint8_t *name, size_t name_len, const float *box, size_t box_len) { return 0; }
WEAK uint64_t bloodcast_drag_end(void) { return 0; }
WEAK void bloodcast_drag_finish(void) { }
WEAK float bloodcast_palette_x(void) { return 0; }
WEAK float bloodcast_palette_y(void) { return 0; }
WEAK void bloodcast_right_press(float x, float y, uint64_t control) { }
WEAK uint64_t bloodcast_menu_press(uint64_t row) { return 0; }
WEAK uint64_t bloodcast_menu_state(void) { return 0; }
WEAK void bloodcast_form_open(const uint8_t *text, size_t text_len) { }
WEAK void bloodcast_form_show(const uint8_t *text, size_t text_len) { }
WEAK void bloodcast_form_close(void) { }
WEAK uint64_t bloodcast_flow_start(void) { return 0; }
WEAK void bloodcast_flow_reset(void) { }
WEAK void bloodcast_flow_back(void) { }
WEAK uint64_t bloodcast_flow_state(void) { return 0; }
WEAK uint64_t bloodcast_form_busy(void) { return 0; }
WEAK uint64_t bloodcast_form_event(uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_form_choose_app(void) { }
WEAK void bloodcast_form_choose_folder(void) { }
WEAK void bloodcast_form_record(uint64_t on) { }
WEAK uint64_t bloodcast_desktop_colors(void) { return 0; }
WEAK uint64_t bloodcast_appear(uint64_t how) { return 0; }
WEAK uint64_t bloodcast_opening(uint64_t light, float right, float down, const uint8_t *text, size_t text_len) { return 0; }
WEAK void bloodcast_opening_leaves(void) { }
WEAK void bloodcast_palette_plain(uint64_t on) { }
WEAK void bloodcast_drag_window(void) { }
WEAK uint64_t bloodcast_fold_window(uint64_t now) { return 0; }
WEAK void bloodcast_form_choose_export(void) { }
WEAK void bloodcast_form_ask_words(const uint8_t *name, size_t name_len, uint64_t wrong) { }
WEAK uint64_t bloodcast_backup_files(const uint8_t *path, size_t path_len, uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_form_press(const uint8_t *name, size_t name_len) { return 0; }
WEAK void bloodcast_form_key(uint64_t ch, uint64_t code, uint64_t mods) { }
WEAK uint64_t bloodcast_form_state(void) { return 0; }
WEAK float bloodcast_form_middle(void) { return 0; }
WEAK float bloodcast_form_top(void) { return 0; }
WEAK float bloodcast_form_room(uint64_t side) { return 0; }
WEAK uint64_t bloodcast_reader(void) { return 0; }
WEAK void bloodcast_look_for(const uint8_t *what, size_t what_len) { }
WEAK uint64_t bloodcast_found(uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_own_list(uint64_t on) { }
WEAK void bloodcast_look_for_apps(void) { }
WEAK uint64_t bloodcast_apps_found(uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_list_folder(uint64_t dated, const uint8_t *path, size_t path_len) { }
WEAK uint64_t bloodcast_folder(uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_texts_unread(void) { return 0; }
WEAK uint64_t bloodcast_texts_state(void) { return 0; }
WEAK void bloodcast_texts_forget(void) { }
WEAK uint64_t bloodcast_picture_copy(uint64_t id) { return 0; }
WEAK uint64_t bloodcast_kept_copy(const uint8_t *name, size_t name_len) { return 0; }
WEAK uint64_t bloodcast_wallpaper(const uint8_t *name, size_t name_len, const uint8_t *folder, size_t folder_len) { return 0; }
WEAK void bloodcast_show_large(const uint8_t *text, size_t text_len) { }
WEAK uint64_t bloodcast_clipboard_empty(void) { return 0; }
WEAK void bloodcast_pictures_keep(const uint8_t *ids, size_t ids_len) { }
WEAK uint64_t bloodcast_copies_open(const uint8_t *path, size_t path_len) { return 0; }
WEAK uint64_t bloodcast_copies_opened(uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_copies_keep(const uint8_t *path, size_t path_len, const uint8_t *text, size_t text_len, const uint8_t *ids, size_t ids_len) { return 0; }
WEAK uint64_t bloodcast_copies_state(void) { return 0; }
WEAK void bloodcast_copies_wait(void) { }
WEAK uint64_t bloodcast_copies_drop(const uint8_t *path, size_t path_len) { return 0; }
WEAK uint64_t bloodcast_read_picture(uint64_t id, const uint8_t *path, size_t path_len) { return 0; }
WEAK uint64_t bloodcast_file_ready(uint64_t why, const uint8_t *path, size_t path_len) { return 0; }
WEAK uint64_t bloodcast_real_paths(const uint8_t *paths, size_t paths_len, uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_file_copy(const uint8_t *path, size_t path_len) { return 0; }
WEAK uint64_t bloodcast_extension_thumb(const uint8_t *name, size_t name_len, float w, float h, float scale, float radius, uint32_t ink, uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_thumb(const uint8_t *name, size_t name_len, float w, float h, float scale, float radius, uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_facts_soon(void) { }
WEAK uint64_t bloodcast_file_facts(const uint8_t *path, size_t path_len, uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_openers(const uint8_t *path, size_t path_len, uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_open_with(const uint8_t *path, size_t path_len, const uint8_t *app, size_t app_len) { return 0; }
WEAK uint64_t bloodcast_trash(const uint8_t *path, size_t path_len) { return 0; }
WEAK void bloodcast_look(const uint8_t *path, size_t path_len) { }
WEAK uint64_t bloodcast_looking(void) { return 0; }
WEAK uint64_t bloodcast_processes(uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_events_right(void) { return 0; }
WEAK void bloodcast_events_ask(void) { }
WEAK void bloodcast_events_read(uint64_t days) { }
WEAK uint64_t bloodcast_events(uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_events_drop(void) { }
WEAK uint64_t bloodcast_stop_process(int64_t pid, uint64_t force, const uint8_t *path, size_t path_len) { return 0; }
WEAK void bloodcast_ask_around(void) { }
WEAK uint64_t bloodcast_around(uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_quit_app(const uint8_t *path, size_t path_len) { return 0; }
WEAK uint64_t bloodcast_quit_there(const uint8_t *path, size_t path_len) { return 0; }
WEAK uint64_t bloodcast_hide_app(const uint8_t *path, size_t path_len) { return 0; }
WEAK uint64_t bloodcast_restart_app(const uint8_t *path, size_t path_len) { return 0; }
WEAK uint64_t bloodcast_end_app(uint64_t anew, const uint8_t *path, size_t path_len) { return 0; }
WEAK uint64_t bloodcast_open(uint64_t as_text, const uint8_t *what, size_t what_len) { return 0; }
WEAK uint64_t bloodcast_reveal(const uint8_t *path, size_t path_len) { return 0; }
WEAK uint64_t bloodcast_run(uint64_t own_rights, uint64_t keep, const uint8_t *command, size_t command_len) { return 0; }
WEAK uint64_t bloodcast_talk_open(void) { return 0; }
WEAK void bloodcast_talk_fetch(uint64_t talk, const uint8_t *parts, size_t parts_len) { }
WEAK void bloodcast_talk_send(uint64_t talk, const uint8_t *parts, size_t parts_len) { }
WEAK void bloodcast_talk_tool(uint64_t talk, const uint8_t *lock, size_t lock_len, const uint8_t *parts, size_t parts_len) { }
WEAK void bloodcast_talk_script(uint64_t talk, const uint8_t *parts, size_t parts_len) { }
WEAK void bloodcast_talk_image(uint64_t talk, const uint8_t *parts, size_t parts_len) { }
WEAK void bloodcast_talk_line(uint64_t talk, const uint8_t *parts, size_t parts_len) { }
WEAK uint64_t bloodcast_talk_ready(uint64_t talk) { return 0; }
WEAK void bloodcast_talk_close(uint64_t talk) { }
WEAK uint64_t bloodcast_talk_failed(uint64_t talk, uint64_t at) { return 0; }
WEAK uint64_t bloodcast_talk_read(uint64_t talk, uint64_t at, uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_talk_redo(uint64_t talk, uint64_t at) { }
WEAK uint64_t bloodcast_talk_head(uint64_t talk, uint64_t at, uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_talk_change(uint64_t talk, uint64_t at, const uint8_t *head, size_t head_len, const uint8_t *body, size_t body_len) { }
WEAK uint64_t bloodcast_signin_listen(uint64_t port, uint64_t seconds, const uint8_t *state, size_t state_len, const uint8_t *page, size_t page_len) { return 0; }
WEAK int64_t bloodcast_signin_answer(uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_signin_stop(void) { }
WEAK uint64_t bloodcast_talk_start(uint64_t talk, const uint8_t *folders, size_t folders_len, const uint8_t *parts, size_t parts_len, const uint8_t *facts, size_t facts_len) { return 0; }
WEAK uint64_t bloodcast_run_over(void) { return 0; }
WEAK uint64_t bloodcast_run_size(uint64_t run) { return 0; }
WEAK uint64_t bloodcast_run_read(uint64_t run, uint64_t from, uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_run_drop(uint64_t run) { }
WEAK uint64_t bloodcast_run_stop(uint64_t run, uint64_t force) { return 0; }
WEAK uint64_t bloodcast_run_in_terminal(const uint8_t *command, size_t command_len) { return 0; }
WEAK uint64_t bloodcast_run_failure(void) { return 0; }
WEAK int64_t bloodcast_clipboard_stamp(void) { return 0; }
WEAK void bloodcast_selected_ask(void) { }
WEAK uint64_t bloodcast_selected_ready(void) { return 0; }
WEAK void bloodcast_selected_drop(void) { }
WEAK int64_t bloodcast_selected_text(uint8_t *out, size_t out_len) { return 0; }
WEAK int64_t bloodcast_selected_files(uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_clipboard_ready(int64_t stamp, uint64_t most) { return 0; }
WEAK int64_t bloodcast_clipboard_files(int64_t stamp, uint8_t *out, size_t out_len) { return 0; }
WEAK int64_t bloodcast_clipboard_text(int64_t stamp, uint8_t *out, size_t out_len) { return 0; }
WEAK int64_t bloodcast_clipboard_style(int64_t stamp, uint64_t most, uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_style_copy(uint64_t style, const uint8_t *text, size_t text_len) { return 0; }
WEAK int64_t bloodcast_clipboard_picture(int64_t stamp, uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_clipboard_denied(void) { return 0; }
WEAK void bloodcast_mark_secret(void) { }
WEAK uint64_t bloodcast_lock_screen(void) { return 0; }
WEAK uint64_t bloodcast_window_powers(void) { return 0; }
WEAK void bloodcast_window_ask(uint64_t what, uint64_t id, int64_t x, int64_t y, int64_t w, int64_t h) { }
WEAK uint64_t bloodcast_window_told(uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_window_drop(void) { }
WEAK void bloodcast_windows_ask(void) { }
WEAK uint64_t bloodcast_windows_found(uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_windows_forget(void) { }
WEAK uint64_t bloodcast_volume_told(uint8_t *out, size_t out_len) { return 0; }
WEAK int64_t bloodcast_volume(uint64_t what, uint64_t amount) { return 0; }
WEAK void bloodcast_sounds_ask(uint64_t what, const uint8_t *id, size_t id_len) { }
WEAK uint64_t bloodcast_sounds_told(uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_media(uint64_t which) { return 0; }
WEAK uint64_t bloodcast_stay_awake(uint64_t on) { return 0; }
WEAK void bloodcast_keep_time(uint64_t on) { }
WEAK uint64_t bloodcast_pick_color(void) { return 0; }
WEAK int64_t bloodcast_picked_color(void) { return 0; }
WEAK uint64_t bloodcast_all_apps(uint64_t what) { return 0; }
WEAK uint64_t bloodcast_installed_apps(uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_login_item(void) { return 0; }
WEAK uint64_t bloodcast_set_login_item(uint64_t on) { return 0; }
WEAK uint64_t bloodcast_opened_at_login(void) { return 0; }
WEAK uint64_t bloodcast_hand_over(void) { return 0; }
WEAK uint64_t bloodcast_tongues(uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_words(const uint8_t *text, size_t text_len, uint64_t right, const uint8_t *code, size_t code_len) { }
WEAK uint64_t bloodcast_version(uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_app_name(const uint8_t *path, size_t path_len, uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_replaced(void) { return 0; }
WEAK void bloodcast_hide_keys(uint64_t on) { }
WEAK int64_t bloodcast_utc_offset(void) { return 0; }
WEAK uint64_t bloodcast_machine(uint64_t which, uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_meaning(const uint8_t *word, size_t word_len, uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_places(const uint8_t *pages, size_t pages_len, uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_date_words(const uint8_t *locale, size_t locale_len, uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_front_app(uint64_t remember, uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_target_stays(void) { return 0; }
WEAK int64_t bloodcast_target(void) { return 0; }
WEAK uint64_t bloodcast_target_covered(void) { return 0; }
WEAK uint64_t bloodcast_copied_in(uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_paste_rights(void) { return 0; }
WEAK uint64_t bloodcast_can_paste(void) { return 0; }
WEAK uint64_t bloodcast_ask_paste(void) { return 0; }
WEAK void bloodcast_step_aside(void) { }
WEAK void bloodcast_allow(uint64_t what) { }
WEAK void bloodcast_paste(int64_t back, const uint8_t *sorry, size_t sorry_len) { }
WEAK void bloodcast_tell(const uint8_t *text, size_t text_len) { }
WEAK void bloodcast_ring(const uint8_t *text, size_t text_len) { }
WEAK uint64_t bloodcast_keys_moved(void) { return 0; }
WEAK uint64_t bloodcast_key_code(uint64_t ch, uint64_t cmd, uint64_t fallback) { return 0; }
WEAK uint64_t bloodcast_typed_with_cmd(uint64_t code) { return 0; }
WEAK uint64_t bloodcast_shortcut_taken(uint64_t code, uint64_t mods) { return 0; }
WEAK uint64_t bloodcast_shortcut_kept(uint64_t code, uint64_t mods) { return 0; }
WEAK uint64_t bloodcast_shortcut_by_hand(void) { return 0; }
WEAK float bloodcast_scale(uint64_t settings) { return 0; }
WEAK uint64_t bloodcast_name_key(const uint8_t *name, size_t name_len, uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_draw_icon(uint64_t kind, uint64_t wait, float box, float pt, float scale, uint32_t ink, const uint8_t *name, size_t name_len, uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_forget_icons(void) { }
WEAK void bloodcast_icon_ahead(float box, float scale, const uint8_t *name, size_t name_len) { }
WEAK uint64_t bloodcast_icon_kept(const uint8_t *how, size_t how_len, const uint8_t *name, size_t name_len, uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_icon_keep(const uint8_t *how, size_t how_len, const uint8_t *name, size_t name_len, const uint8_t *px, size_t px_len) { }
WEAK void bloodcast_icons_made(const uint8_t *lines, size_t lines_len) { }
WEAK uint64_t bloodcast_icons_asked(uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_begin(void) { }
WEAK void bloodcast_hurry(void) { }
WEAK void bloodcast_check_icons(void) { }
WEAK uint64_t bloodcast_icons_outdated(void) { return 0; }
WEAK uint64_t bloodcast_emoji_known(const uint8_t *lines, size_t lines_len, uint8_t *out, size_t out_len) { return 0; }
WEAK uint64_t bloodcast_menus_read(void) { return 0; }
WEAK uint64_t bloodcast_menus_found(uint8_t *out, size_t out_len) { return 0; }
WEAK void bloodcast_menus_drop(void) { }
WEAK uint64_t bloodcast_menus_choose(uint64_t id, const uint8_t *sorry, size_t sorry_len) { return 0; }
WEAK uint64_t bloodcast_photograph(uint64_t settings, const uint8_t *path, size_t path_len) { return 0; }
WEAK void bloodcast_guide_frame(uint64_t window, float width, const float *rects, size_t rects_len, const uint32_t *parents, size_t parents_len, const uint8_t *names, size_t names_len, const uint8_t *text, size_t text_len, const void *quads, size_t quads_len, const void *runs, size_t runs_len, const void *images, size_t images_len) { }
WEAK void bloodcast_guide_picture(uint64_t image, uint64_t wide, uint64_t tall, uint64_t least, const uint8_t *name, size_t name_len, const uint8_t *px, size_t px_len) { }
WEAK void bloodcast_guide_save(const uint8_t *path, size_t path_len) { }
WEAK void bloodcast_guide_form(const uint8_t *name, size_t name_len, const uint8_t *text, size_t text_len) { }
