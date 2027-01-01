// Emoji: which ones this macOS has, and that they are drawn whole and in the middle.
#import "../../native/mac/shared.h"

uint64_t bloodcast_emoji_known(const uint8_t *lines, size_t len, uint8_t *out, size_t cap);
uint64_t bloodcast_emoji_draw(NSString *text, float box, float pt, float scale, uint8_t *out, size_t cap);
NSString *bloodcast_text_of(const uint8_t *bytes, size_t len) { return [[NSString alloc] initWithBytes:bytes length:len encoding:NSUTF8StringEncoding] ?: @""; }

static int failed;
static void expect(const char *what, bool ok) { printf("%s emoji: %s\n", ok ? "ok  " : "FAIL", what), failed += !ok; }

static uint8_t g_dots[128 * 128 * 4];
// What is free on the left, the top, the right and the bottom of what was drawn.
static bool room(size_t side, int out[4]) {
    int left = (int)side, top = (int)side, right = -1, low = -1;
    for (int y = 0; y < (int)side; y++) for (int x = 0; x < (int)side; x++) {
        if (g_dots[((size_t)y * side + (size_t)x) * 4 + 3] <= 40) continue;
        left = MIN(left, x), right = MAX(right, x), top = MIN(top, y), low = MAX(low, y);
    }
    out[0] = left, out[1] = top, out[2] = (int)side - 1 - right, out[3] = (int)side - 1 - low;
    return right >= 0;
}

int main(void) {
    @autoreleasepool {
        static const char all[] = "😀\na\n😀😀\n🇩🇪\n👩‍👩‍👧\n\n😀 x\n🫡";
        uint8_t known[9] = { 9, 9, 9, 9, 9, 9, 9, 9, 9 };
        expect("each line is told of", bloodcast_emoji_known((const uint8_t *)all, sizeof all - 1, known, 9) == 8 && known[8] == 9);
        expect("one picture is known, also one of several parts", known[0] == 1 && known[3] == 1 && known[4] == 1);
        expect("letters, two pictures and nothing are not", !known[1] && !known[2] && !known[5] && !known[6]);
        expect("no more are told than there is room for", bloodcast_emoji_known((const uint8_t *)all, sizeof all - 1, known, 2) == 2);
        int free_at[4];
        bool middle = true, whole = true;
        for (NSString *one in @[@"😀", @"🫡", @"🇩🇪", @"👩‍👩‍👧", @"✈️", @"📏"]) for (int large = 0; large < 2; large++) {
            size_t side = bloodcast_emoji_draw(one, 32, large ? 32 : 22, 2, g_dots, sizeof g_dots);
            if (side != 64 || !room(side, free_at)) { whole = false; continue; }
            middle &= abs(free_at[0] - free_at[2]) <= 3 && abs(free_at[1] - free_at[3]) <= 3;
            whole &= MIN(MIN(free_at[0], free_at[1]), MIN(free_at[2], free_at[3])) >= 1;
        }
        expect("each is in the middle", middle);
        expect("and none is cut off", whole);
        bloodcast_emoji_draw(@"😀", 32, 22, 2, g_dots, sizeof g_dots);
        bool straight = false;
        for (size_t i = 0; i < 64 * 64; i++) straight |= g_dots[i * 4 + 3] && g_dots[i * 4 + 3] < 100 && g_dots[i * 4] > g_dots[i * 4 + 3] + 40;
        expect("its edge has the whole color, and only the alpha is less", straight);
        expect("letters, nothing and too little room give no picture", !bloodcast_emoji_draw(@"a", 32, 22, 2, g_dots, sizeof g_dots) && !bloodcast_emoji_draw(@"", 32, 22, 2, g_dots, sizeof g_dots) && !bloodcast_emoji_draw(@"😀", 32, 22, 2, g_dots, 64 * 64 * 4 - 1) && !bloodcast_emoji_draw(@"😀", 0, 22, 2, g_dots, sizeof g_dots));
    }
    return failed != 0;
}
