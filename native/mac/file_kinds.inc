// What kind of file something is, as one letter: d folder, i image, v video, a audio, t document, z archive, p app, o anything
// else. macOS knows no type for an ending that none of the installed apps has named, so the common ones are here too.
static NSArray<NSString *> *endings_of(char kind) {
    switch (kind) {
        case 'v': return @[@"mkv", @"webm", @"flv", @"ogv", @"vob", @"wmv", @"rmvb"];
        case 'a': return @[@"ogg", @"opus", @"wma", @"ape", @"mka"];
        case 'z': return @[@"rar", @"7z", @"zst", @"lz4", @"lzma", @"lha", @"xz"];
        case 't': return @[@"tex", @"bib", @"rst", @"org", @"typ", @"srt", @"epub", @"djvu", @"mobi", @"odt", @"ods", @"odp", @"cts", @"jsx", @"vue", @"svelte", @"rs", @"go", @"kt"];
        default: return @[];
    }
}

// macOS takes TypeScript for films, which have the same endings and are far larger.
#define SCRIPT_MOST 2000000
static NSString *const kScript = @"(kMDItemFSSize < 2000000 && (kMDItemFSName == \"*.ts\"c || kMDItemFSName == \"*.mts\"c))";

static bool is_script(NSString *ending, long long size) { return size < SCRIPT_MOST && ([ending isEqual:@"ts"] || [ending isEqual:@"mts"]); }

static char kind_of(NSArray<NSString *> *tree, NSString *name, long long size) {
    if ([tree containsObject:@"com.apple.application"]) return 'p';
    if ([tree containsObject:@"public.folder"]) return 'd';
    NSString *ending = name.pathExtension.lowercaseString;
    if (is_script(ending, size)) return 't';
    if ([tree containsObject:@"public.image"]) return 'i';
    if ([tree containsObject:@"public.movie"]) return 'v';
    if ([tree containsObject:@"public.audio"]) return 'a';
    if ([tree containsObject:@"public.archive"] || [tree containsObject:@"public.disk-image"]) return 'z';
    if ([tree containsObject:@"public.composite-content"] || [tree containsObject:@"public.text"] || [tree containsObject:@"public.presentation"] || [tree containsObject:@"public.spreadsheet"]) return 't';
    for (const char *k = "vazt"; *k; k++) if ([endings_of(*k) containsObject:ending]) return *k;
    return 'o';
}

static NSString *condition_for(char kind) {
    NSString *types;
    switch (kind) {
        case 'd': return @"kMDItemContentTypeTree == \"public.folder\"";
        case 'i': return @"kMDItemContentTypeTree == \"public.image\"";
        case 'v': types = @"(kMDItemContentTypeTree == \"public.movie\" && (kMDItemFSSize >= 2000000 || (kMDItemFSName != \"*.ts\"c && kMDItemFSName != \"*.mts\"c)))"; break;
        case 'a': types = @"kMDItemContentTypeTree == \"public.audio\""; break;
        case 'z': types = @"kMDItemContentTypeTree == \"public.archive\" || kMDItemContentTypeTree == \"public.disk-image\""; break;
        case 't': types = [@"kMDItemContentTypeTree == \"public.composite-content\" || kMDItemContentTypeTree == \"public.text\" || kMDItemContentTypeTree == \"public.presentation\" || kMDItemContentTypeTree == \"public.spreadsheet\" || " stringByAppendingString:kScript]; break;
        default: return nil;
    }
    NSMutableArray<NSString *> *named = [NSMutableArray array];
    for (NSString *ending in endings_of(kind)) [named addObject:[NSString stringWithFormat:@"kMDItemFSName == \"*.%@\"c", ending]];
    return [NSString stringWithFormat:@"(%@ || (kMDItemContentTypeTree != \"public.folder\" && (%@)))", types, [named componentsJoinedByString:@" || "]];
}

// "folder taxes" and "taxes folder" ask for a folder, unless a name has that word itself.
static NSString *folder_word(NSArray<NSString *> *words) {
    if (words.count > 1) for (NSString *w in @[words.firstObject, words.lastObject]) if ([@[@"folder", @"folders"] containsObject:w.lowercaseString]) return w;
    return nil;
}
