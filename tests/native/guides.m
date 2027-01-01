// Checks what the guides find, see native/mac/guides.inc: on made-up rows, and on a view of AppKit. It shows no window.
#include "../../native/mac/guides.m"

NSString *bloodcast_text_of(const uint8_t *bytes, size_t len) { return [[NSString alloc] initWithBytes:bytes length:len encoding:NSUTF8StringEncoding]; }
const char *bloodcast_language(uint32_t *turn) { *turn = 0; return ""; }
NSWindow *bloodcast_palette_window(void) { return nil; }
NSWindow *bloodcast_settings_window(void) { return nil; }
NSView *bloodcast_words_view(void) { return nil; }

static int g_failed;
static void check(BOOL ok, NSString *what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what.UTF8String);
    g_failed += !ok;
}

static Thing word(const char *path, float start, float end, float base) {
    Thing t = { .kind = THING_TEXT, .room = 0, .l = start, .start = start, .r = end, .end = end, .t = base - 10, .b = base, .base = base, .middle = base - 5 };
    snprintf(t.path, sizeof t.path, "%s", path);
    return t;
}

static Thing picture_at(const char *path, float x, float y, float side) {
    Thing t = { .room = 0 };
    box_in(&t, THING_ICON, CGRectMake(x, y, side, side), CGRectMake(x, y, side, side), 0);
    snprintf(t.path, sizeof t.path, "%s", path);
    return t;
}

static const Miss *found(const Guides *g, const char *what, float off) {
    for (int i = 0; i < g->miss_count; i++) if (!strcmp(g->misses[i].what, what) && fabsf(g->misses[i].off - off) < 0.05f) return &g->misses[i];
    return NULL;
}

static Guides with(Thing *things, int count) {
    Guides g = { .count = count, .room_count = 1 };
    g.rooms = calloc(1, sizeof(Room));
    g.rooms[0] = (Room){ 0, 0, 760, 500, -1, "root" };
    g.things = malloc(sizeof(Thing) * (size_t)count);
    memcpy(g.things, things, sizeof(Thing) * (size_t)count);
    guides_find(&g);
    return g;
}

int main(void) {
    @autoreleasepool {
        // A text, a second one a little to the right, and an emoji a little to the left.
        Guides g = with((Thing[]){ word("one", 24, 90, 40), word("two", 25.5f, 120, 80), picture_at("emoji", 22, 100, 20) }, 3);
        check(found(&g, "starts", 1.5f) && found(&g, "starts", 2) && found(&g, "starts", 3.5f), @"two texts and an emoji that nearly begin in one line are found, each with the other");
        check(!found(&g, "ends", 30), @"and words of other lengths may end anywhere");
        guides_free(&g);
        g = with((Thing[]){ word("one", 24, 90, 40), word("two", 24.2f, 120, 80), picture_at("emoji", 24, 100, 20) }, 3);
        check(g.miss_count == 0 && g.shared_count == 1, @"in one line they are quiet");
        guides_free(&g);
        g = with((Thing[]){ word("one", 24, 90, 40), word("two", 24, 93, 80) }, 2);
        check(g.miss_count == 0, @"and nobody lines up the ends of words that begin in one line");
        guides_free(&g);
        g = with((Thing[]){ word("title", 54, 100, 40), word("note", 700, 736, 41.5f), picture_at("icon", 24, 28, 14) }, 3);
        check(found(&g, "baselines", 1.5f) != NULL, @"two words in a row have one baseline");
        guides_free(&g);
        g = with((Thing[]){ word("title", 54, 100, 40), picture_at("icon", 24, 31, 14) }, 2);
        check(found(&g, "middles", 3) != NULL, @"and a picture has its middle at that of the capital letters");
        guides_free(&g);
        Thing rows[12];
        for (int i = 0; i < 12; i++) rows[i] = i < 6 ? word("row/title", 54, 100 + i * 7, 40 + 30 * i) : picture_at("row/icon", i == 9 ? 26 : 24, 25 + 30 * (i - 6), 20);
        g = with(rows, 12);
        check(found(&g, "starts", 2) && found(&g, "starts", 2)->times == 1, @"the one icon among six that is moved is found");
        guides_free(&g);
        Thing outer = { .room = 0 }, inner = { .room = 0 };
        box_in(&outer, THING_BOX, CGRectMake(10, 10, 200, 100), CGRectMake(10, 10, 200, 100), 20);
        box_in(&inner, THING_BOX, CGRectMake(16, 16, 188, 88), CGRectMake(16, 16, 188, 88), 10);
        g = with((Thing[]){ outer, inner }, 2);
        check(found(&g, "corners", 4) != NULL, @"a corner in a corner is as much less round as it is further in");
        guides_free(&g);

        // View, App and View again, all ending in one line, and a menu that lies over a row.
        Thing notes[3] = { word("note", 709, 736, 80), word("note", 714, 736, 110), word("note", 709, 736, 140) };
        for (int i = 0; i < 3; i++) strcpy(notes[i].text, i == 1 ? "App" : "View");
        g = with(notes, 3);
        check(g.miss_count == 0, @"words that end in one line begin where they do, also when one is there twice");
        guides_free(&g);
        Thing row = { .room = 0 };
        box_in(&row, THING_BOX, CGRectMake(18, 84, 724, 34), CGRectMake(18, 84, 724, 34), 0);
        g = with((Thing[]){ row, word("menu", 516, 560, 109) }, 2);
        const bool in_a_row = found(&g, "middles", 3) != NULL;
        g.rooms = realloc(g.rooms, 2 * sizeof(Room));
        g.rooms[1] = (Room){ 502, 84, 248, 230, 0, "menu" }, g.room_count = 2, g.things[1].room = 1;
        guides_find(&g);
        check(in_a_row && !found(&g, "middles", 3), @"a word stands in the middle of its row, but one of a menu over it does not");
        guides_free(&g);

        // A frame as Blood hands it over: the window, a row in it and a pill of glass, with a word in each.
        const float rooms[] = { 0, 0, 760, 500, 0, 0, 760, 500, 10, 60, 740, 34, 10, 60, 740, 34, 10, 458, 100, 32, 0, 0, 0, 0 };
        const uint32_t parents[] = { 0, 0, 0 };
        uint8_t runs[128] = { 0 };
        for (int i = 0; i < 2; i++) {
            const float box[4] = { i ? 22 : 24, i ? 466 : 69, 40, 16 };
            const uint32_t from = (uint32_t)i * 3, len = 3;
            const uint16_t size = 13 * 16;
            uint8_t *r = runs + i * 64;
            memcpy(r, box, 16), memcpy(r + 32, &from, 4), memcpy(r + 36, &len, 4), memcpy(r + 40, &size, 2);
            r[47] = 255;
        }
        const char *names = "root\nrow\nupdate";
        bloodcast_guide_frame(0, 0, rooms, 24, parents, 3, (const uint8_t *)names, strlen(names), (const uint8_t *)"HatHut", 6, NULL, 0, runs, 2, NULL, 0);
        check(g_search.count == 3 && found(&g_search, "starts", 2), @"the words of a frame are read, and those on glass that begin 2 points before the others are found");
        bloodcast_guide_frame(0, 760, rooms, 24, parents, 3, (const uint8_t *)names, strlen(names), (const uint8_t *)"HatHut", 6, NULL, 0, runs, 2, NULL, 0);
        check(g_search.rooms[2].x == 650, @"and in a window that is turned round, what holds them is turned too");

        NSView *top = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 300, 200)];
        for (int i = 0; i < 2; i++) {
            NSTextField *f = [NSTextField labelWithString:i ? @"Second" : @"First"];
            f.font = [NSFont systemFontOfSize:13];
            [f sizeToFit];
            [f setFrameOrigin:NSMakePoint(20 + 2 * i, 100 - 30 * i)];
            [top addSubview:f];
        }
        read_window(&g, top);
        const Miss *m = found(&g, "starts", 2);
        check(g.count == 2 && m && fabsf(g.things[0].start - (22 + (float)bearing_of([NSFont systemFontOfSize:13]))) < 0.3f, @"the labels of a window are read where their letters are");
    }
    return g_failed != 0;
}
