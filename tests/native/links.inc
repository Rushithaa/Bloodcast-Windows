// Links to folders in the own list. All of these are made up, in a folder of their own in /tmp.

// A disk that does not answer.
char *realpath(const char *path, char *out) {
    static char *(*real)(const char *, char *);
    if (!real) real = dlsym(RTLD_NEXT, "realpath$DARWIN_EXTSN");
    if (strstr(path, "zqsilent")) sleep(3);
    return real(path, out);
}

static void link_to(NSString *folder, NSString *name, NSString *to) { symlink(to.fileSystemRepresentation, [folder stringByAppendingPathComponent:name].fileSystemRepresentation); }

// The paths in `folder` of what is found, in order.
static NSString *paths_in(const List *l, NSString *folder, NSString *query, NSString *place) {
    NSMutableArray<NSString *> *paths = [NSMutableArray array];
    for (NSString *line in find_listed(l, query, 0, place, kListed)) [paths addObject:[[line componentsSeparatedByString:@"\t"][0] substringFromIndex:folder.length + 1]];
    return [[paths sortedArrayUsingSelector:@selector(compare:)] componentsJoinedByString:@"|"];
}

static void check_many_links(NSString *home, NSString *disk) {
    NSString *many = [home stringByAppendingPathComponent:@"Many"];
    make(many, @"zqmany.txt", 0);
    for (int i = 0; i < 10000; i++) link_to(many, [NSString stringWithFormat:@"to %d", i], i % 2 ? [disk stringByAppendingPathComponent:@"Papers"] : @"zqmany.txt");
    List l = {};
    CFAbsoluteTime from = CFAbsoluteTimeGetCurrent();
    list_again(&l, home);
    double took = CFAbsoluteTimeGetCurrent() - from;
    printf("      files: a list with 10000 links takes %.0f ms\n", took * 1000);
    if (took > 2 || !is_sound(&l)) puts("FAIL  files: ten thousand links take too long or break the list"), g_bad = 1;
    expect(@"one of ten thousand links to the same folder", @([paths_in(&l, home, @"zqlink paper", @"mac") componentsSeparatedByString:@"|"].count).stringValue, @"1");
    drop_list(&l);
    [NSFileManager.defaultManager removeItemAtPath:many error:nil];
}

static void check_links(void) {
    char made[] = "/private/tmp/bloodcast-links.XXXXXX";
    if (!mkdtemp(made)) { puts("FAIL  files: no temp folder for links"); g_bad = 1; return; }
    NSFileManager *files = NSFileManager.defaultManager;
    NSString *root = @(made), *home = [root stringByAppendingPathComponent:@"home"], *disk = [root stringByAppendingPathComponent:@"disk"], *papers = [disk stringByAppendingPathComponent:@"Papers"];
    write_to(papers, @"zqlink paper.txt", @"a zqinkwell", 0);
    make(papers, @"deeper/zqlink deep.txt", 0);
    make(papers, @"node_modules/zqlink nobody.txt", 0);
    make(disk, @"zqlink beside.txt", 0);
    make(home, @"Folder/zqlink own.txt", 0);
    link_to(papers, @"zqlink back", @"..");
    link_to(home, @"Papers", papers);
    List l = {};
    list_again(&l, home);
    expect(@"a link to another disk", paths_in(&l, home, @"zqlink", @"mac"), @"Folder/zqlink own.txt|Papers/deeper/zqlink deep.txt|Papers/zqlink back|Papers/zqlink paper.txt");
    expect(@"a link to a folder is a folder", paths_in(&l, home, @"papers folder", @"mac"), @"Papers");
    expect(@"folders read again through a link", read_since(&l, home), @"0");
    save_list(&l, true);
    List back = saved_list(true);
    expect(@"links in a list from the disk", paths_in(&back, home, @"zqlink deep", @"mac"), @"Papers/deeper/zqlink deep.txt");
    drop_list(&back);
    unlink(list_path(true).fileSystemRepresentation);
    expect(@"left out by the path of the link", paths_in(&l, home, @"zqlink", [@"mac\x1F" stringByAppendingString:[home stringByAppendingPathComponent:@"Papers/deeper"]]), @"Folder/zqlink own.txt|Papers/zqlink back|Papers/zqlink paper.txt");
    expect(@"left out by the path on the disk", paths_in(&l, home, @"zqlink", [@"mac\x1F" stringByAppendingString:papers]), @"Folder/zqlink own.txt");

    link_to(home, @"Up", @"..");
    link_to(home, @"Here", @".");
    link_to(home, @"One", @"Two"), link_to(home, @"Two", @"One");
    link_to(home, @"Beside", @"Folder");
    link_to(home, @"Nowhere", [disk stringByAppendingPathComponent:@"none"]);
    link_to(home, @"zqlink file.txt", [disk stringByAppendingPathComponent:@"zqlink beside.txt"]);
    link_to(home, @"Same", papers);
    link_to(home, @"Inner", [papers stringByAppendingPathComponent:@"deeper"]);
    link_to(home, @"Fonts", @"/System/Library/Fonts"), link_to(home, @"All", @"/");
    link_to(home, @"zqlink.app", papers), link_to(home, @".zqlink", papers), link_to(home, @"node_modules", disk);
    list_again(&l, home);
    NSString *all = paths_in(&l, home, @"zqlink", @"mac");
    all = [all stringByReplacingOccurrencesOfString:@"Same/" withString:@"Papers/"];
    expect(@"links of every kind", all, @"Folder/zqlink own.txt|Inner/zqlink deep.txt|Papers/zqlink back|Papers/zqlink paper.txt|zqlink file.txt");
    if (!is_sound(&l)) puts("FAIL  files: the list with links is not whole"), g_bad = 1;
    for (NSString *name in @[@"Same", @"Inner"]) [files removeItemAtPath:[home stringByAppendingPathComponent:name] error:nil];
    list_again(&l, home);
    expect(@"after the other links are gone", paths_in(&l, home, @"zqlink deep", @"mac"), @"Papers/deeper/zqlink deep.txt");

    link_to(home, @"zqsilent", disk);
    CFAbsoluteTime from = CFAbsoluteTimeGetCurrent();
    list_again(&l, home);
    if (CFAbsoluteTimeGetCurrent() - from > 2) puts("FAIL  files: a disk that does not answer holds up the list"), g_bad = 1;
    expect(@"beside a disk that does not answer", paths_in(&l, home, @"zqlink paper", @"mac"), @"Papers/zqlink paper.txt");
    unlink([home stringByAppendingPathComponent:@"zqsilent"].fileSystemRepresentation);
    if (is_allowed_disk(&(struct statfs){ .f_mntonname = "/Volumes/Server" })) puts("FAIL  files: a server is taken for a disk"), g_bad = 1;

    [files moveItemAtPath:disk toPath:[root stringByAppendingPathComponent:@"gone"] error:nil];
    list_again(&l, home);
    expect(@"when the disk is gone", paths_in(&l, home, @"zqlink", @"mac"), @"Folder/zqlink own.txt|zqlink file.txt");
    [files moveItemAtPath:[root stringByAppendingPathComponent:@"gone"] toPath:disk error:nil];
    list_again(&l, home);
    expect(@"when it is there again", paths_in(&l, home, @"zqlink paper", @"mac"), @"Papers/zqlink paper.txt");
    drop_list(&l);
    check_many_links(home, disk);
    let_list_age();
    dispatch_sync(search_queue(false), ^{ drop_list(&g_list); });
    expect(@"words inside a file in a link", answer_as(@"files\nw", @"zqinkwell", @"zqlink paper.txt"), @"zqlink paper.txt");
    wait_for_list();
    bloodcast_own_list(0);
    dispatch_sync(search_queue(false), ^{});
    [files removeItemAtPath:root error:nil];
}
