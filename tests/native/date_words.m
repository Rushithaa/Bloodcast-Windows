// Checks native/mac/date_words.inc with the calendars that macOS has in other countries.
#import <Foundation/Foundation.h>

static NSString *bloodcast_text_of(const uint8_t *bytes, size_t len) { return [[NSString alloc] initWithBytes:bytes length:len encoding:NSUTF8StringEncoding]; }
static uint64_t bloodcast_put_text(NSString *text, uint8_t *out, size_t cap) {
    NSData *d = [text dataUsingEncoding:NSUTF8StringEncoding];
    if (d.length > cap) return 0;
    memcpy(out, d.bytes, d.length);
    return d.length;
}
#include "../../native/mac/date_words.inc"

static int g_failed;
static void check(bool ok, const char *what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    g_failed += !ok;
}

static NSArray<NSString *> *lines_for(const char *locale) {
    uint8_t out[4096];
    return [bloodcast_text_of(out, bloodcast_date_words((const uint8_t *)locale, strlen(locale), out, sizeof out)) componentsSeparatedByString:@"\n"];
}
static NSString *december(const char *locale) { return [lines_for(locale)[0] componentsSeparatedByString:@"\t"].lastObject; }

int main(void) {
    @autoreleasepool {
        check([december("de-DE") isEqual:@"Dezember"] && lines_for("de-DE").count == 9, "months have the names of the language");
        check([december("fa-IR") isEqual:@"دسامبر"], "the twelfth month in Iran is December, and not Esfand");
        check([december("ar-SA") isEqual:@"ديسمبر"], "nor is it Dhu al-Hijjah in Saudi Arabia");
        check([december("th-TH") isEqual:@"ธันวาคม"] && ![lines_for("th-TH")[5] containsString:@"G"], "a year of this count has no name of another era");
        check(!lines_for("xx-XX")[0].length, "a locale that macOS does not know has none");
    }
    return g_failed != 0;
}
