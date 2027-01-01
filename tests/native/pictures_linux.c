// Asks a tall picture for a size that fits its box, rather than for its whole height at the box's width.
#include "../../native/linux/pictures.c"
#include <assert.h>

extern int mock_own_w, mock_own_h, mock_asked_w, mock_asked_h;

static bool one(int w, int h, int box_w, int box_h, int *asked_long) {
    mock_own_w = w, mock_own_h = h;
    mock_asked_w = mock_asked_h = 0;
    PictureBox box = { .kind = PICTURE_THUMB, .w = (uint32_t)box_w, .h = (uint32_t)box_h, .scale = 1.0f };
    uint8_t out[100 * 100 * 4];
    int got_w = 0, got_h = 0;
    bool ok = draw_picture(&box, "mock.png", out, &got_w, &got_h);
    *asked_long = mock_asked_w > mock_asked_h ? mock_asked_w : mock_asked_h;
    return ok && got_w >= 1 && got_h >= 1 && got_h <= box_h && got_w <= box_w;
}

int main(void) {
    int tall = 0, wide = 0;
    bool a = one(1, 1000, 100, 100, &tall);
    bool b = one(1000, 1, 100, 100, &wide);
    bool good = a && b && tall <= 100 && wide <= 100;
    printf("%s pictures: a picture is asked for no more than its box holds\n", good ? "ok  " : "FAIL");
    if (!good) printf("     tall asked %d, wide asked %d\n", tall, wide);
    return !good;
}
