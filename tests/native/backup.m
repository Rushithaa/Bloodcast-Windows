// A backup as macOS packs it: what Bloodcast reads of one, and what it makes of one that is damaged. Its folder is given.
#import <AppleArchive/AppleArchive.h>
#import "../../native/mac/shared.h"

uint64_t bloodcast_backup_files(const uint8_t *file, size_t len, uint8_t *out, size_t cap);
NSString *bloodcast_text_of(const uint8_t *bytes, size_t len) { return [[NSString alloc] initWithBytes:bytes length:len encoding:NSUTF8StringEncoding] ?: @""; }

static int failed;
static void expect(const char *what, bool ok) { printf("%s backup: %s\n", ok ? "ok  " : "FAIL", what), failed += !ok; }

static NSString *g_path;
// Packs pairs of a path and its bytes. One without bytes is a folder.
static void pack(NSArray *files) {
    AAByteStream to = AAFileStreamOpenWithPath(g_path.fileSystemRepresentation, O_WRONLY | O_CREAT | O_TRUNC, 0600), packed = AACompressionOutputStreamOpen(to, AA_COMPRESSION_ALGORITHM_LZFSE, 1 << 20, 0, 0);
    AAArchiveStream out = AAEncodeArchiveOutputStreamOpen(packed, NULL, NULL, 0, 0);
    for (NSUInteger i = 0; i < files.count; i += 2) {
        NSData *bytes = files[i + 1] == NSNull.null ? nil : files[i + 1];
        const char *path = [files[i] UTF8String];
        AAHeader head = AAHeaderCreate();
        AAHeaderSetFieldUInt(head, UINT32_MAX, AA_FIELD_TYP, bytes ? AA_ENTRY_TYPE_REG : AA_ENTRY_TYPE_DIR);
        AAHeaderSetFieldString(head, UINT32_MAX, AA_FIELD_PAT, path, strlen(path));
        if (bytes) AAHeaderSetFieldBlob(head, UINT32_MAX, AA_FIELD_DAT, bytes.length);
        AAArchiveStreamWriteHeader(out, head);
        if (bytes.length) AAArchiveStreamWriteBlob(out, AA_FIELD_DAT, bytes.bytes, bytes.length);
        AAHeaderDestroy(head);
    }
    AAArchiveStreamClose(out), AAByteStreamClose(packed), AAByteStreamClose(to);
}

static NSData *text(NSString *s) { return [s dataUsingEncoding:NSUTF8StringEncoding]; }
static NSString *told(size_t cap) {
    NSMutableData *out = [NSMutableData dataWithLength:cap];
    uint64_t n = bloodcast_backup_files((const uint8_t *)g_path.UTF8String, strlen(g_path.UTF8String), out.mutableBytes, cap);
    return n > cap ? @"too much" : [[NSString alloc] initWithBytes:out.bytes length:n encoding:NSUTF8StringEncoding];
}

int main(int count, char **words) {
    @autoreleasepool {
        if (count != 2) return 2;
        g_path = [@(words[1]) stringByAppendingPathComponent:@"backup"];
        NSMutableData *noise = [NSMutableData dataWithLength:300000];
        arc4random_buf(noise.mutableBytes, noise.length);
        pack(@[@"snippets", NSNull.null, @"manifest.json", text(@"{}"), @"history/1.png", noise, @"snippets/caf\u00E9.md", text(@"h\u00E9llo\n"), @"snippets/.hidden.md", text(@"no"), @"snippets/a.png", text(@"no"),
               @"notes/deep/b.TXT", text(@""), @"notes/tab\there.md", text(@"no"), @"notes/old.md", [NSData dataWithBytes:"caf\xE9" length:4], @"other/manifest.json", text(@"no"), @"quicklinks.json", text(@"[]")]);
        expect("the texts are read with their names and lengths, and nothing else", [told(1 << 20) isEqualToString:@"manifest.json\t2\n{}snippets/caf\u00E9.md\t7\nh\u00E9llo\nnotes/deep/b.TXT\t0\nquicklinks.json\t2\n[]"]);
        expect("more than there is room for is told as such", [told(5000) isEqualToString:@"large"]);
        NSData *whole = [NSData dataWithContentsOfFile:g_path];
        [[whole subdataWithRange:NSMakeRange(0, whole.length / 2)] writeToFile:g_path atomically:NO];
        expect("one that is cut off is none, and not a part of one", !told(1 << 20).length);
        NSMutableData *bad = whole.mutableCopy;
        // The picture before them is not read, so nobody notices when that is damaged.
        memset((uint8_t *)bad.mutableBytes + bad.length - 200, 0x55, 150);
        [bad writeToFile:g_path atomically:NO];
        expect("nor is a damaged one", !told(1 << 20).length);
        pack(@[@"manifest.json", text(@"{}"), @"notes/long.md", [NSMutableData dataWithLength:2000001]]);
        expect("a text of two million letters is too large", [told(8 << 20) isEqualToString:@"large"]);
        pack(@[]);
        expect("nothing is in an empty one", !told(1 << 20).length);
        [text(@"only some words") writeToFile:g_path atomically:NO];
        expect("another file is none", !told(1 << 20).length);
        [NSFileManager.defaultManager removeItemAtPath:g_path error:nil];
        expect("nor is one that is gone", !told(1 << 20).length && !bloodcast_backup_files((const uint8_t *)"", 0, NULL, 0));
    }
    return failed != 0;
}
