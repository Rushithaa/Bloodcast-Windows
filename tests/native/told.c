// A short message stays long enough to be read, and a long one not forever.
#include "../../native/told.h"
#include <stdio.h>
#include <string.h>

static int failed;

static void check(int ok, const char *what) {
    printf("%s told: %s\n", ok ? "ok  " : "FAIL", what);
    failed |= !ok;
}

int main(void) {
    const char *sentence = "“Empty Trash” failed. Check System Settings, Privacy & Security, Automation";
    check(told_ms(strlen("Copied"), 2000) == 2000, "a word is there for two seconds");
    check(told_ms(strlen(sentence), 2000) >= 4500, "a sentence with something to do in it stays longer");
    check(told_ms(100000, 2000) == 6000 && told_ms((size_t)-1, 2000) == 6000, "nothing stays longer than six seconds");
    return failed;
}
