// Grows and shifts the film buffers while they still hold their old items.
#include "../../native/linux/films.c"
#include <assert.h>

int main(void) {
    void *kept = NULL;
    size_t room = 0;
    int start[] = { 7 };
    int *first = longer(&kept, &room, start, 1, 0, sizeof *start, 0);
    assert(first && first[0] == 7);
    int *grown = longer(&kept, &room, kept, 1, 4, sizeof *start, 1);
    bool grew = grown && grown[1] == 7;
    int items[] = { 1, 2, 3, 4, 5, 6 };
    memcpy(grown, items, sizeof items);
    int *shifted = longer(&kept, &room, kept, 6, 0, sizeof *items, 2);
    bool moved = shifted && shifted[2] == 1 && shifted[7] == 6;
    printf("%s films: a film buffer grows and shifts without reading freed or overlapping memory\n", grew && moved ? "ok  " : "FAIL");
    free(kept);
    return !(grew && moved);
}
