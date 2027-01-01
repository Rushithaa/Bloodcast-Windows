// Measures the own list of files against Spotlight, with the code of the app. See files.sh.
#define LIST_ENDING @".measured"
#include "../native/mac/files_mac.m"
#include <mach-o/dyld.h>
#include <libproc.h>
#include <mach/mach.h>

void bloodcast_wake_loop(void) {}
NSString *bloodcast_shown_name(NSString *path) { return path; }
NSString *bloodcast_text_of(const uint8_t *b, size_t n) { return [[NSString alloc] initWithBytes:b length:n encoding:NSUTF8StringEncoding]; }
uint64_t bloodcast_put_text(NSString *text, uint8_t *out, size_t cap) { (void)text, (void)out, (void)cap; return 0; }

const char *bloodcast_self_path(void) {
    static char path[PATH_MAX];
    uint32_t room = sizeof path;
    return _NSGetExecutablePath(path, &room) ? NULL : path;
}

static double now_ms(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e6; }

static double processor_ms(void) {
    struct rusage u;
    getrusage(RUSAGE_SELF, &u);
    return (u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1e3 + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e3;
}

static double memory_mb(void) {
    task_vm_info_data_t info;
    mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
    return task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &n) ? 0 : info.phys_footprint / 1e6;
}

static double most_memory_mb(void) {
    struct rusage_info_v4 info;
    return proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&info) ? 0 : info.ri_lifetime_max_phys_footprint / 1e6;
}

static void make_files(const char *folder, long count) {
    static const char *const words[] = { "report", "invoice", "holiday", "budget", "notes", "photo", "garden", "summer", "contract", "music", "recipe", "travel", "draft", "meeting", "letter", "school" };
    static const char *const endings[] = { "txt", "pdf", "png", "jpg", "docx", "swift", "mp3", "zip" };
    dispatch_apply((size_t)(count / 100), dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^(size_t k) {
        char path[PATH_MAX];
        snprintf(path, sizeof path, "%s/%s %zu", folder, words[k % 16], k / 1000);
        mkdir(path, 0700);
        snprintf(path, sizeof path, "%s/%s %zu/%s %zu", folder, words[k % 16], k / 1000, words[k / 16 % 16], k);
        mkdir(path, 0700);
        size_t n = strlen(path);
        for (size_t i = 0; i < 100; i++) {
            uint32_t r = (uint32_t)((k * 100 + i) * 2654435761u);
            snprintf(path + n, sizeof path - n, "/%s %s %zu.%s", words[r >> 28], words[r >> 24 & 15], k * 100 + i, endings[r >> 21 & 7]);
            int fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
            if (fd >= 0) close(fd);
        }
    });
}

static int by_size(const void *a, const void *b) { return *(double *)a < *(double *)b ? -1 : *(double *)a > *(double *)b; }

// What `find` takes for each of `asked`, and what it finds first.
static NSArray<NSArray<NSString *> *> *measure(const char *what, NSArray<NSString *> *asked, NSArray<NSString *> *(^find)(NSString *)) {
    NSMutableArray *all = [NSMutableArray array];
    double *took = calloc(asked.count * 5, sizeof *took);
    for (int round = 0; round < 5; round++) {
        [all removeAllObjects];
        for (NSUInteger i = 0; i < asked.count; i++) {
            @autoreleasepool {
                double from = now_ms();
                NSMutableArray<NSString *> *paths = [NSMutableArray array];
                for (NSString *line in find(asked[i])) [paths addObject:short_path([line componentsSeparatedByString:@"\t"][0]).precomposedStringWithCanonicalMapping];
                took[(NSUInteger)round * asked.count + i] = now_ms() - from;
                [all addObject:paths];
            }
        }
    }
    size_t n = asked.count * 5;
    qsort(took, n, sizeof *took, by_size);
    printf("%-34s %7.1f ms in the middle, %7.1f ms for the 95th of 100, %7.1f ms at the most\n", what, took[n / 2], took[n * 95 / 100], took[n - 1]);
    free(took);
    return all;
}

// Looks for `query` inside the files, twice: the first time has the documents read.
static void measure_inside(const List *l, NSString *query, bool spotlight) {
    for (int i = 0; i < 2; i++) {
        double from = now_ms(), used = processor_ms();
        __block double first = 0;
        NSArray<NSString *> *own = find_inside_listed(l, query, @"mac", atomic_load(&g_asked), ^(NSArray<NSString *> *lines) { if (!first && lines.count) first = now_ms() - from; });
        printf("  %-20s %6.0f ms, the first after %5.0f ms, %6.0f ms of processor, %2lu files\n", i ? "again" : query.UTF8String, now_ms() - from, first ?: now_ms() - from, processor_ms() - used, own.count);
    }
    if (!spotlight) return;
    double from = now_ms();
    NSUInteger known = find_inside(query, @"home", atomic_load(&g_asked)).count;
    printf("  %-20s %6.0f ms, %2lu files in the home folder\n", "with Spotlight", now_ms() - from, known);
}

int main(int count, char **args) {
    if (bloodcast_reader()) return 0;
    @autoreleasepool {
        if (count < 3) return 2;
        const char *folder = args[1];
        if (!strcmp(args[2], "make")) { make_files(folder, atol(args[3])); return 0; }
        g_list_top = folder;
        List l = {}, none = {};
        for (int i = 0; i < 3; i++) {
            double before = memory_mb(), from = now_ms(), used = processor_ms();
            drop_list(&l);
            __block double first = 0;
            list_files(&l, true, &none, ^{ if (!first && g_list_read) first = now_ms() - from; });
            printf("%-34s %7.0f ms, %.0f ms of processor, %.1f MB more memory. %zu names in %zu folders\n", i ? "Listing all of it again" : "Listing for the first time", now_ms() - from, processor_ms() - used, memory_mb() - before, l.file_count, l.folder_count);
        }
        for (int i = 0; i < 2; i++) {
            List now = {};
            double from = now_ms(), used = processor_ms();
            list_files(&now, true, &l, ^{});
            printf("%-34s %7.0f ms, %.0f ms of processor\n", "Seeing what changed", now_ms() - from, processor_ms() - used);
            drop_list(&l);
            l = now;
        }
        double from = now_ms();
        save_list(&l, true);
        double saved = now_ms();
        List back = saved_list(true);
        struct stat st = {};
        stat(list_path(true).fileSystemRepresentation, &st);
        printf("%-34s %7.0f ms, %.1f MB on the disk\n", "Reading the kept list", now_ms() - saved, st.st_size / 1e6);
        (void)from;
        drop_list(&back);
        unlink(list_path(true).fileSystemRepresentation);
        NSMutableArray<NSString *> *asked = [NSMutableArray array];
        for (int i = 3; i < count; i++) [asked addObject:@(args[i])];
        const List *list = &l;
        NSArray *own = measure("A search in the own list", asked, ^(NSString *q) { return find_listed(list, q, 0, @"mac", kListed); });
        if (strcmp(args[2], "alone")) {
            NSString *in = [@(folder) stringByAppendingString:@"/"];
            NSArray *known = measure("The same with Spotlight", asked, ^(NSString *q) { return find_files(q, 0, @"home", kListed); });
            for (NSUInteger i = 0; i < asked.count; i++) {
                NSArray<NSString *> *theirs = [known[i] filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"SELF BEGINSWITH %@", in]], *ours = own[i];
                NSMutableOrderedSet *both = [NSMutableOrderedSet orderedSetWithArray:theirs];
                [both intersectSet:[NSSet setWithArray:ours]];
                printf("  %-20s own %2lu, Spotlight %2lu there, %2lu in both, first %s\n", asked[i].UTF8String, ours.count, theirs.count, both.count, ours.count && theirs.count ? [ours[0] isEqual:theirs[0]] ? "the same" : "another" : "-");
                if (getenv("SHOW")) {
                    for (NSString *p in theirs) if (![ours containsObject:p]) printf("      only Spotlight: %s\n", p.UTF8String);
                    for (NSString *p in ours) if (![theirs containsObject:p]) printf("      only own: %s\n", p.UTF8String);
                }
            }
        }
        puts("Words inside files");
        for (NSString *q in asked) measure_inside(&l, q, strcmp(args[2], "alone"));
        stat(documents_path().fileSystemRepresentation, &st);
        printf("%-34s %.1f MB on the disk, %.0f MB of memory at the most\n", "What the documents say", access(documents_path().fileSystemRepresentation, F_OK) ? 0 : st.st_size / 1e6, most_memory_mb());
        unlink(documents_path().fileSystemRepresentation);
        drop_list(&l);
    }
}
