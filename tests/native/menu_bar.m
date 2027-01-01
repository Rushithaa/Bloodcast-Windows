// Checks native/mac/menu_bar.inc and the fonts of native/mac/type.m in the languages, without a menu bar or a window. It takes
// the folder that `scripts/texts.py pack` wrote.
#import <AppKit/AppKit.h>
#include "../../native/mac/shared.h"
static void bloodcast_words_changed(void) {}
#include "../../native/words.inc"
#include "../../native/mac/menu_bar.inc"

// Beside assets, as an executable that is not in an app.
const char *bloodcast_self_path(void) {
    static char path[4096];
    return realpath("package.blood", path);
}
static int g_failed;
static void check(BOOL ok, NSString *what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what.UTF8String);
    g_failed += !ok;
}

// As tongue.blood does.
static void speak(NSString *folder, NSString *code) {
    NSString *(^read)(NSString *) = ^(NSString *name) { return [NSString stringWithContentsOfFile:[folder stringByAppendingPathComponent:name] encoding:NSUTF8StringEncoding error:nil]; };
    NSMutableString *words = [NSMutableString string];
    if (code.length) {
        NSArray *texts = [read(@"texts") componentsSeparatedByString:@"\n"], *said = [read(code) componentsSeparatedByString:@"\n"];
        for (NSUInteger i = 0; i + 1 < said.count && i < texts.count; i++) {
            NSArray *key = [texts[i] componentsSeparatedByString:@"\t"];
            if (key.count == 2 && [said[i + 1] length]) [words appendFormat:@"%@\t%@\n", key[1], said[i + 1]];
        }
    }
    NSData *all = [words dataUsingEncoding:NSUTF8StringEncoding];
    bloodcast_words(all.bytes, all.length, 0, (const uint8_t *)code.UTF8String, strlen(code.UTF8String));
}

static NSMenu *add_menu(NSMenu *bar, NSString *title, NSArray<NSString *> *rows) {
    NSMenuItem *top = [bar addItemWithTitle:title action:nil keyEquivalent:@""];
    top.submenu = [[NSMenu alloc] initWithTitle:title];
    for (NSString *does in rows) [top.submenu addItemWithTitle:@"English" action:does.length ? NSSelectorFromString(does) : nil keyEquivalent:@""];
    return top.submenu;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 2) return 2;
        NSString *folder = @(argv[1]);
        NSMenu *bar = [NSMenu new];
        NSMenu *app = add_menu(bar, @"Bloodcast", @[@"hide:", @"hideOtherApplications:", @"unhideAllApplications:", @"cmdQuit:", @"own:"]);
        NSMenu *edit = add_menu(bar, @"Edit", @[@"undo:", @"redo:", @"cut:", @"copy:", @"paste:", @"selectAll:"]);
        NSMenu *window = add_menu(bar, @"Window", @[@"performMiniaturize:", @"performZoom:", @"performClose:"]);
        NSMenu *help = add_menu(bar, @"Help", @[]);
        NSString *(^all)(void) = ^{
            NSMutableArray *out = [NSMutableArray array];
            for (NSMenu *m in @[app, edit, window, help]) [out addObject:[[@[m.title] arrayByAddingObjectsFromArray:[m.itemArray valueForKey:@"title"]] componentsJoinedByString:@","]];
            return [out componentsJoinedByString:@"/"];
        };
        NSString *english = @"Bloodcast,Hide Bloodcast,Hide Others,Show All,Quit Bloodcast,English/Edit,Undo,Redo,Cut,Copy,Paste,Select All/Window,Minimize,Zoom,Close/Help";
        speak(folder, @""); say_bar(bar, help);
        check([all() isEqual:english], @"the menu bar in English");
        speak(folder, @"zh-Hans"); say_bar(bar, help);
        check([all() isEqual:@"Bloodcast,隐藏 Bloodcast,隐藏其他,全部显示,退出 Bloodcast,English/编辑,撤销,重做,剪切,复制,粘贴,全选/窗口,最小化,缩放,关闭/帮助"], [@"in Simplified Chinese at once: " stringByAppendingString:all()]);
        check([WM(@"Clear", @"look") isEqual:@"透明"] && ![W(@"Clear") isEqual:@"透明"], @"a see-through icon is not a cleared one");
        NSString *(^font)(void) = ^{
            NSFont *f = bloodcast_font(13, 0);
            CTFontRef used = CTFontCreateForString((__bridge CTFontRef)f, CFSTR("骨"), CFRangeMake(0, 1));
            NSString *name = CFBridgingRelease(CTFontCopyPostScriptName(used));
            CFRelease(used);
            return name;
        };
        NSMutableDictionary *fonts = [NSMutableDictionary dictionary];
        for (NSString *code in @[@"zh-Hans", @"zh-Hant", @"zh-HK", @"ja", @"ko", @"zh-Hans"]) {
            speak(folder, code); say_bar(bar, help);
            NSString *now = font();
            if (fonts[code]) check([fonts[code] isEqual:now], @"and back again");
            fonts[code] = now;
            NSString *wanted = @{@"zh-Hans": @"SC", @"zh-Hant": @"TC", @"zh-HK": @"HK", @"ja": @"Hira", @"ko": @"KR"}[code];
            check([now containsString:wanted] || ([code isEqual:@"ko"] && [now containsString:@"Gothic"]), [NSString stringWithFormat:@"%@ has its own characters: %@", code, now]);
            check([all() rangeOfString:@"Hide Others"].location == NSNotFound && ![window.title isEqual:@"Window"], [NSString stringWithFormat:@"%@ has its own menus", code]);
        }
        speak(folder, @""); say_bar(bar, help);
        check([all() isEqual:english], @"and in English again");
    }
    return g_failed != 0;
}
