// Reads the small files in a backup that macOS packed. Everything stays in memory: nothing is unpacked to the disk.
#import <AppleArchive/AppleArchive.h>
#import <Foundation/Foundation.h>
#import "shared.h"

// One file of it, and how many there can be. A backup of a long history of pictures has many.
#define MOST_IN_FILE 2000000
#define MOST_FILES 200000

static BOOL is_wanted(NSString *path) {
    if ([@[@"manifest.json", @"quicklinks.json", @"custom-commands.json"] containsObject:path]) return YES;
    if (![path hasPrefix:@"snippets/"] && ![path hasPrefix:@"notes/"]) return NO;
    NSString *name = path.lastPathComponent, *end = name.pathExtension.lowercaseString;
    return ![name hasPrefix:@"."] && ([end isEqualToString:@"md"] || [end isEqualToString:@"txt"]) && ![path containsString:@"\n"] && ![path containsString:@"\t"];
}

static NSString *path_in(AAHeader header) {
    char path[4096];
    size_t n = 0;
    int at = AAHeaderGetKeyIndex(header, AA_FIELD_PAT);
    if (at < 0 || AAHeaderGetFieldString(header, (uint32_t)at, sizeof path, path, &n) != 0) return nil;
    return [[NSString alloc] initWithBytes:path length:n encoding:NSUTF8StringEncoding];
}

// Goes through all of them. Returns nil for what is no such file, or a damaged one.
static NSMutableData *read_all(AAArchiveStream in, uint64_t cap, BOOL *large) {
    NSMutableData *out = [NSMutableData data];
    AAHeader header = NULL;
    BOOL whole = NO;
    NSUInteger seen = 0;
    for (; seen < MOST_FILES; seen++) {
        int got = AAArchiveStreamReadHeader(in, &header);
        if (got <= 0) { whole = got == 0 && seen > 0; break; }
        NSString *path = path_in(header);
        uint64_t size = 0, start = 0;
        int at = AAHeaderGetKeyIndex(header, AA_FIELD_DAT);
        // What isn't read is passed over with the next heading.
        if (!path || at < 0 || AAHeaderGetFieldBlob(header, (uint32_t)at, &size, &start) != 0 || !is_wanted(path)) continue;
        if (size > MOST_IN_FILE || out.length + size + 5000 > cap) { *large = YES; break; }
        NSMutableData *some = [NSMutableData dataWithLength:size];
        if (size && AAArchiveStreamReadBlob(in, AA_FIELD_DAT, some.mutableBytes, size) != 0) break;
        if (![[NSString alloc] initWithData:some encoding:NSUTF8StringEncoding]) continue;
        [out appendData:[[NSString stringWithFormat:@"%@\t%llu\n", path, size] dataUsingEncoding:NSUTF8StringEncoding]];
        [out appendData:some];
    }
    if (seen == MOST_FILES) *large = YES;
    if (header) AAHeaderDestroy(header);
    return whole ? out : nil;
}

// Writes the name, the length and the text of each file that Bloodcast looks at. "large" when they are too many, and
// nothing when `file` is no backup.
uint64_t bloodcast_backup_files(const uint8_t *file, size_t len, uint8_t *out, size_t cap) {
    @autoreleasepool {
        NSString *path = bloodcast_text_of(file, len);
        AAByteStream bytes = path.length ? AAFileStreamOpenWithPath(path.fileSystemRepresentation, O_RDONLY, 0) : NULL;
        AAByteStream unpacked = bytes ? AADecompressionInputStreamOpen(bytes, 0, 0) : NULL;
        AAArchiveStream in = unpacked ? AADecodeArchiveInputStreamOpen(unpacked, NULL, NULL, 0, 0) : NULL;
        BOOL large = NO;
        NSData *all = in ? read_all(in, cap, &large) : nil;
        if (in) AAArchiveStreamClose(in);
        if (unpacked) AAByteStreamClose(unpacked);
        if (bytes) AAByteStreamClose(bytes);
        if (large) all = [@"large" dataUsingEncoding:NSUTF8StringEncoding];
        if (!all.length || all.length > cap) return 0;
        memcpy(out, all.bytes, all.length);
        return all.length;
    }
}
