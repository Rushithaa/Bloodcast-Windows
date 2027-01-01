// A stand-in for GdkPixbuf that records the size a picture is asked for and gives one pixel of each kind.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int mock_own_w = 1, mock_own_h = 1000;
int mock_asked_w, mock_asked_h;

typedef struct {
    int refs, width, height, rowstride, channels;
    uint8_t *pixels;
} MockPixbuf;

int gdk_pixbuf_get_file_info(const char *path, int *w, int *h) {
    (void)path;
    *w = mock_own_w, *h = mock_own_h;
    return 1;
}

void *gdk_pixbuf_new_from_file_at_scale(const char *path, int w, int h, int preserve, void **error) {
    (void)path, (void)preserve, (void)error;
    mock_asked_w = w, mock_asked_h = h;
    MockPixbuf *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->refs = 1, p->width = w, p->height = h, p->rowstride = w * 4, p->channels = 4;
    p->pixels = calloc((size_t)w * (size_t)h, 4);
    if (!p->pixels) return free(p), NULL;
    for (int i = 0; i < w * h; i++) p->pixels[i * 4] = 255, p->pixels[i * 4 + 3] = 255;
    return p;
}

void *gdk_pixbuf_apply_embedded_orientation(void *p) {
    ((MockPixbuf *)p)->refs++;
    return p;
}
int gdk_pixbuf_get_width(const void *p) { return ((const MockPixbuf *)p)->width; }
int gdk_pixbuf_get_height(const void *p) { return ((const MockPixbuf *)p)->height; }
int gdk_pixbuf_get_rowstride(const void *p) { return ((const MockPixbuf *)p)->rowstride; }
int gdk_pixbuf_get_n_channels(const void *p) { return ((const MockPixbuf *)p)->channels; }
const uint8_t *gdk_pixbuf_get_pixels(const void *p) { return ((const MockPixbuf *)p)->pixels; }
void g_object_unref(void *p) {
    MockPixbuf *m = p;
    if (!m || --m->refs) return;
    free(m->pixels);
    free(m);
}
char *g_compute_checksum_for_string(int type, const char *text, long len) {
    (void)type, (void)text, (void)len;
    return strdup("mock");
}
