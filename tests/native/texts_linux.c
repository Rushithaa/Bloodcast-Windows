// Reads a program's text while one of them hangs, one is slow and one prints too much.
#include "../../native/linux/texts.c"
#include <assert.h>

int main(void) {
    pid_t who = 0;
    int ended = 0;
    uint64_t started = bloodcast_now_ns();
    char *out = said_by((char *[]){ "sh", "-c", "sleep 30", NULL }, forgotten, &who, SIZE_MAX, &ended, 1000);
    uint64_t took = (bloodcast_now_ns() - started) / 1000000ull;
    bool hung = !out && who == 0 && took >= 900 && took < 3000;
    printf("%s texts: a reader that gives no sign is given up after its time\n", hung ? "ok  " : "FAIL");
    free(out);
    char *slow = said_by((char *[]){ "sh", "-c", "sleep 15; printf slow", NULL }, forgotten, &who, SIZE_MAX, &ended, PICTURE_WAIT_MS);
    bool waited = slow && !strcmp(slow, "slow") && who == 0 && ended == 0;
    printf("%s texts: a slow reader of 15 seconds is still read as a picture\n", waited ? "ok  " : "FAIL");
    free(slow);
    char *said = said_by((char *[]){ "sh", "-c", "printf hello", NULL }, forgotten, &who, SIZE_MAX, &ended, PICTURE_WAIT_MS);
    bool good = said && !strcmp(said, "hello") && who == 0 && ended == 0;
    printf("%s texts: a reader that answers is heard\n", good ? "ok  " : "FAIL");
    free(said);
    char *much = said_by((char *[]){ "sh", "-c", "head -c 40000000 /dev/zero | tr '\\0' x", NULL }, forgotten, &who, 1000, &ended, 1000);
    bool capped = much && strlen(much) == 1000 && who == 0 && ended == 0;
    printf("%s texts: a reader stops at the most that is wanted\n", capped ? "ok  " : "FAIL");
    free(much);
    return !(hung && waited && good && capped);
}
