// Watches the windows on the screen until the setup is there: nothing may cover all of it before, as the opening would.
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <xcb/xcb.h>

int main(void) {
    xcb_connection_t *x = xcb_connect(NULL, NULL);
    if (xcb_connection_has_error(x)) return puts("FAIL opening: no screen"), 1;
    const xcb_screen_t *on = xcb_setup_roots_iterator(xcb_get_setup(x)).data;
    for (int turn = 0; turn < 300; turn++, usleep(50000)) {
        xcb_query_tree_reply_t *all = xcb_query_tree_reply(x, xcb_query_tree(x, on->root), NULL);
        for (int i = 0; all && i < all->children_len; i++) {
            xcb_window_t w = xcb_query_tree_children(all)[i];
            xcb_get_window_attributes_reply_t *is = xcb_get_window_attributes_reply(x, xcb_get_window_attributes(x, w), NULL);
            xcb_get_geometry_reply_t *size = xcb_get_geometry_reply(x, xcb_get_geometry(x, w), NULL);
            bool seen = is && size && is->map_state == XCB_MAP_STATE_VIEWABLE;
            int wide = seen ? size->width : 0, high = seen ? size->height : 0;
            free(is), free(size);
            if (wide >= on->width_in_pixels && high >= on->height_in_pixels) return puts("FAIL opening: it covers a screen that the processor draws"), 1;
            if (wide > 500 && high > 300) return puts("ok   opening: without a graphics card the setup comes at once"), 0;
        }
        free(all);
    }
    return puts("FAIL opening: nothing came"), 1;
}
