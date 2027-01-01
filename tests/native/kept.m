// What is kept of icons and names comes back as it was, and not once the app, macOS or the file itself is another.
#import <AppKit/AppKit.h>
#include <stdatomic.h>
static unsigned g_turn;
unsigned bloodcast_icon_turn(void) { return g_turn; }
static char g_self[1024];
const char *bloodcast_self_path(void) { return g_self; }
NSString *bloodcast_text_of(const uint8_t *bytes, size_t len) { return [[NSString alloc] initWithBytes:bytes length:len encoding:NSUTF8StringEncoding]; }
static atomic_int g_fonts;
NSFont *bloodcast_font(CGFloat pt, int role) { (void)role; g_fonts++; return [NSFont systemFontOfSize:pt]; }
NSData *bloodcast_sharp_icon(NSImage *icon, size_t side) { (void)icon; return [NSData dataWithBytes:"" length:side ? 1 : 0]; }
#include "../../native/mac/kept.m"

static int failed;
static void expect(const char *what, bool ok) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failed += !ok;
}
static uint8_t g_px[56 * 56 * 4], g_out[56 * 56 * 4];
static uint64_t ask(const char *how, NSString *name, size_t room) {
    memset(g_out, 0, sizeof g_out);
    const char *n = name.UTF8String;
    return bloodcast_icon_kept((const uint8_t *)how, strlen(how), (const uint8_t *)n, strlen(n), g_out, room);
}
static void give(const char *how, NSString *name) {
    const char *n = name.UTF8String;
    bloodcast_icon_keep((const uint8_t *)how, strlen(how), (const uint8_t *)n, strlen(n), g_px, sizeof g_px);
}

int main(void) {
    @autoreleasepool {
        NSFileManager *files = NSFileManager.defaultManager;
        NSString *home = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString], *app = [home stringByAppendingPathComponent:@"One.app"];
        [files createDirectoryAtPath:[app stringByAppendingPathComponent:@"Contents"] withIntermediateDirectories:YES attributes:nil error:nil];
        setenv("CFFIXED_USER_HOME", home.fileSystemRepresentation, 1);
        strlcpy(g_self, [home stringByAppendingPathComponent:@"self"].fileSystemRepresentation, sizeof g_self);
        for (size_t i = 0; i < sizeof g_px; i++) g_px[i] = (uint8_t)(i * 7 + i / 251);

        expect("nothing is there at first", ask("0 28", app, sizeof g_out) == 0);
        give("0 28", app);
        expect("an icon comes back as it was", ask("0 28", app, sizeof g_out) == 56 && !memcmp(g_px, g_out, sizeof g_px));
        expect("without room it only says that there is one", ask("0 28", app, 0) == 56);
        expect("another size or another app is another icon", !ask("0 24", app, sizeof g_out) && !ask("0 28", [app stringByAppendingString:@"x"], sizeof g_out));
        give("1 16", @"search");
        expect("our own signs are kept as well", ask("1 16", @"search", sizeof g_out) == 56);
        struct stat f;
        NSString *file = file_path();
        expect("nobody else may read it", stat(file.fileSystemRepresentation, &f) == 0 && (f.st_mode & 0777) == 0600);

        // One byte of the picture is another now.
        Head head;
        pread(g_file, &head, sizeof head, 0);
        uint8_t wrong = 0xA5;
        pwrite(g_file, &wrong, 1, (off_t)(sizeof(Head) + SLOTS * sizeof(Slot) + 10));
        expect("a damaged icon is not shown", ask("0 28", app, sizeof g_out) == 0 && head.used == 2);
        give("0 28", app);
        expect("and is made anew", ask("0 28", app, sizeof g_out) == 56);

        // It is asked for, then read, and then read once more.
        (void)ask("0 28", app, 0);
        bool left = false;
        for (size_t i = 0; i < sizeof g_asked / sizeof *g_asked; i++) left = left || g_asked[i].path;
        expect("the question is remembered for the reading", left);
        expect("which gets the same icon", ask("0 28", app, sizeof g_out) == 56 && !memcmp(g_px, g_out, sizeof g_px));
        left = false;
        for (size_t i = 0; i < sizeof g_asked / sizeof *g_asked; i++) left = left || g_asked[i].path;
        expect("what was found out holds for one reading", !left);
        [@"new" writeToFile:[app stringByAppendingPathComponent:@"Contents/Info.plist"] atomically:NO encoding:NSUTF8StringEncoding error:nil];
        expect("an app that was updated has a new icon", ask("0 28", app, sizeof g_out) == 0);

        NSString *notes = @"/System/Applications/Notes.app", *was = [files displayNameAtPath:notes];
        expect("a name is the one that macOS shows, asked or kept", [bloodcast_shown_name(notes) isEqual:was] && [bloodcast_shown_name(notes) isEqual:was]);

        for (int i = 0; i < SLOTS; i++) give("1 16", [NSString stringWithFormat:@"%d", i]);
        pread(g_file, &head, sizeof head, 0);
        expect("it does not grow for ever", head.used <= SLOTS / 4 * 3);
        bloodcast_begin();
        for (int i = 0; i < 100 && !g_fonts; i++) usleep(20000);
        expect("a start begins with the letters at once", g_fonts > 0);
        [files removeItemAtPath:home error:nil];
    }
    return failed != 0;
}
