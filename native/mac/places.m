// The single settings on the pages of System Settings, see places.blood. Each page brings a list of them for the system's
// own search, in the user's language. Apple does not document it: where it is missing or looks different, nothing is found.
#import "shared.h"

static NSString *g_places;
static bool g_reading;

// The words of a list on one line, without the tabs and line ends that would take them for something else.
static NSString *one_line(id text) {
    if (![text isKindOfClass:NSString.class]) return @"";
    NSMutableArray<NSString *> *parts = [NSMutableArray array];
    for (NSString *part in [text componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]) if (part.length) [parts addObject:part];
    return [parts componentsJoinedByString:@" "];
}

static void read_page(NSMutableString *out, NSUInteger number, NSString *page) {
    NSFileManager *files = NSFileManager.defaultManager;
    NSString *home = [page stringByAppendingPathComponent:@"Contents/Resources"];
    NSMutableArray<NSString *> *tongues = [NSMutableArray array];
    for (NSString *name in [files contentsOfDirectoryAtPath:home error:nil]) if ([name.pathExtension isEqual:@"lproj"]) [tongues addObject:name.stringByDeletingPathExtension];
    NSString *best = [NSBundle preferredLocalizationsFromArray:tongues forPreferences:NSLocale.preferredLanguages].firstObject;
    if (!best) return;
    NSString *folder = [home stringByAppendingPathComponent:[best stringByAppendingPathExtension:@"lproj"]];
    for (NSString *name in [files contentsOfDirectoryAtPath:folder error:nil]) {
        if (![name.pathExtension isEqual:@"searchTerms"]) continue;
        NSDictionary *all = [NSDictionary dictionaryWithContentsOfFile:[folder stringByAppendingPathComponent:name]];
        for (NSString *place in all) {
            NSDictionary *group = all[place];
            NSArray *items = [group isKindOfClass:NSDictionary.class] ? group[@"localizableStrings"] : nil;
            if (![items isKindOfClass:NSArray.class]) continue;
            for (NSDictionary *item in items) {
                if (![item isKindOfClass:NSDictionary.class]) continue;
                NSString *title = one_line(item[@"title"]);
                if (title.length) [out appendFormat:@"%lu\t%@\t%@\t%@\n", (unsigned long)number, one_line(place), title, one_line(item[@"index"])];
            }
        }
    }
}

// Writes a line for each setting on `pages`, the paths of their bundles on a line each: the number of the page, where on it
// the setting is, its name and what else it is found by, apart by tabs. Reading takes a tenth of a second, so it is done off
// the main thread: UINT64_MAX says to ask again once the loop has been woken. More than `cap` says how much there is.
uint64_t bloodcast_places(const uint8_t *pages, size_t len, uint8_t *out, size_t cap) {
    if (g_reading) return UINT64_MAX;
    if (g_places) {
        NSUInteger size = [g_places lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
        if (size > cap) return size;
        uint64_t n = bloodcast_put_text(g_places, out, cap);
        g_places = nil;
        return n;
    }
    NSArray<NSString *> *all = [bloodcast_text_of(pages, len) componentsSeparatedByString:@"\n"];
    g_reading = true;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSMutableString *found = [NSMutableString string];
        @autoreleasepool { [all enumerateObjectsUsingBlock:^(NSString *page, NSUInteger i, BOOL *stop) { (void)stop; read_page(found, i, page); }]; }
        dispatch_async(dispatch_get_main_queue(), ^{
            g_places = found;
            g_reading = false;
            bloodcast_wake_loop();
        });
    });
    return UINT64_MAX;
}
