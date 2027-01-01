// Checks what is said about a picture and the copies that are made of it: right size, right way up, nothing in it about where it was taken,
// and never a file in the place of another one. What Linux reads out of a photo is compared with what macOS does.
#import "../../native/mac/shared.h"
#import "../../native/mac/altered.h"
#include "../../native/linux/exif.h"
#import <ImageIO/ImageIO.h>
#import <objc/runtime.h>
#include "stand_ins.inc"

static int g_failed;
static void check(bool ok, const char *what) { if (!ok) { printf("FAIL  %s\n", what); g_failed = 1; } }

// A photo, left half red, that lies on its side and says where it was taken.
static NSData *photo(int w, int h) {
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(NULL, (size_t)w, (size_t)h, 8, 0, space, (CGBitmapInfo)kCGImageAlphaNoneSkipLast);
    CGContextSetRGBFillColor(c, 0, 0, 1, 1), CGContextFillRect(c, CGRectMake(0, 0, w, h));
    CGContextSetRGBFillColor(c, 1, 0, 0, 1), CGContextFillRect(c, CGRectMake(0, 0, w / 2, h));
    CGImageRef image = CGBitmapContextCreateImage(c);
    NSMutableData *all = [NSMutableData data];
    CGImageDestinationRef to = CGImageDestinationCreateWithData((__bridge CFMutableDataRef)all, CFSTR("public.jpeg"), 1, NULL);
    CGImageDestinationAddImage(to, image, (__bridge CFDictionaryRef)@{(id)kCGImagePropertyOrientation: @6,
        (id)kCGImagePropertyTIFFDictionary: @{(id)kCGImagePropertyTIFFMake: @"Kamera \"K\"", (id)kCGImagePropertyTIFFModel: @"One"},
        (id)kCGImagePropertyExifDictionary: @{(id)kCGImagePropertyExifFNumber: @1.8, (id)kCGImagePropertyExifExposureTime: @0.004, (id)kCGImagePropertyExifISOSpeedRatings: @[@200], (id)kCGImagePropertyExifDateTimeOriginal: @"2026:05:01 10:20:30"},
        (id)kCGImagePropertyGPSDictionary: @{(id)kCGImagePropertyGPSLatitude: @52.5, (id)kCGImagePropertyGPSLatitudeRef: @"N", (id)kCGImagePropertyGPSLongitude: @13.25, (id)kCGImagePropertyGPSLongitudeRef: @"E"}});
    CGImageDestinationFinalize(to);
    CFRelease(to), CGImageRelease(image), CGContextRelease(c), CGColorSpaceRelease(space);
    return all;
}

static NSDictionary *json(NSData *said) { return said ? [NSJSONSerialization JSONObjectWithData:said options:0 error:nil] : nil; }
// The folder of the extension, in one that stands for Bloodcast's.
static NSString *g_own;
static NSDictionary *look(NSString *dir, NSString *way) { return json(bloodcast_altered(@[dir, way, g_own, @"0", @"0", @"", @"85", @"", @"", @""])); }
static NSDictionary *make(NSString *dir, NSString *way, NSString *size, NSString *kind, NSString *to, NSString *name, NSString *how) {
    return json(bloodcast_altered(@[dir, way, g_own, size, size, kind, @"70", to, name, how]));
}

// The color at the top left, as 0xRRGGBB.
static unsigned corner(NSString *path) {
    CGImageSourceRef from = CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path], NULL);
    CGImageRef image = from ? CGImageSourceCreateImageAtIndex(from, 0, NULL) : NULL;
    if (!image) return 0;
    uint8_t one[4] = {0};
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(one, 1, 1, 8, 4, space, (CGBitmapInfo)kCGImageAlphaNoneSkipLast);
    size_t w = CGImageGetWidth(image), h = CGImageGetHeight(image);
    CGContextDrawImage(c, CGRectMake(-3, -(double)h + 4, w, h), image);
    CGContextRelease(c), CGColorSpaceRelease(space), CGImageRelease(image), CFRelease(from);
    return (unsigned)one[0] << 16 | (unsigned)one[1] << 8 | one[2];
}

int main(void) {
    @autoreleasepool {
        NSFileManager *fs = NSFileManager.defaultManager;
        NSString *root = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString].stringByStandardizingPath, *kept = [root stringByAppendingPathComponent:@"kept"];
        [fs createDirectoryAtPath:kept withIntermediateDirectories:YES attributes:nil error:nil];
        NSString *ours = [root stringByAppendingString:@"-ours"], *others = [ours stringByAppendingPathComponent:@"extensions/other/kept"];
        g_own = [ours stringByAppendingPathComponent:@"extensions/one"];
        for (NSString *dir in @[[g_own stringByAppendingPathComponent:@"kept"], others]) [fs createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
        NSData *all = photo(400, 200);
        NSString *path = [root stringByAppendingPathComponent:@"Ä Photo.jpg"];
        [all writeToFile:path atomically:YES];
        NSDictionary *said = look(root, @"Ä Photo.jpg");
        check([said[@"width"] intValue] == 200 && [said[@"height"] intValue] == 400 && [said[@"format"] isEqual:@"jpeg"] && [said[@"size"] unsignedIntegerValue] == all.length, "the size of a picture that lies on its side is wrong");
        check([said[@"GPS"][@"Latitude"] doubleValue] == 52.5 && [said[@"Exif"][@"FNumber"] doubleValue] == 1.8, "what a photo says was not found");
        // The same through the eyes of Linux.
        char *text = NULL;
        size_t len = 0;
        FILE *out = open_memstream(&text, &len);
        exif_write(all.bytes, all.length, out);
        fclose(out);
        NSDictionary *other = json([[NSString stringWithFormat:@"{\"a\":1%s}", text] dataUsingEncoding:NSUTF8StringEncoding]);
        free(text);
        for (NSArray *one in @[@[@"TIFF", @"Make"], @[@"TIFF", @"Model"], @[@"TIFF", @"Orientation"], @[@"Exif", @"DateTimeOriginal"], @[@"Exif", @"ISOSpeedRatings"], @[@"GPS", @"LatitudeRef"], @[@"GPS", @"Longitude"], @[@"GPS", @"Latitude"], @[@"Exif", @"FNumber"], @[@"Exif", @"ExposureTime"]]) {
            id a = said[one[0]][one[1]], b = other[one[0]][one[1]];
            check([a isKindOfClass:NSNumber.class] ? fabs([a doubleValue] - [b doubleValue]) < 0.0001 : [a isEqual:b], [[NSString stringWithFormat:@"%@ is %@ on macOS and %@ on Linux", one, a, b] UTF8String]);
        }
        // One that is broken anywhere ends all the same.
        NSMutableData *bad = [all mutableCopy];
        FILE *none = fopen("/dev/null", "w");
        for (NSUInteger i = 0; i < MIN(bad.length, 1200u); i++) for (int k = 0; k < 3; k++) {
            uint8_t was = ((uint8_t *)bad.bytes)[i];
            ((uint8_t *)bad.mutableBytes)[i] = (uint8_t[]){ 0, 255, 127 }[k];
            // On the heap at its exact length, so that a step too far is found.
            uint8_t *copy = malloc(bad.length);
            memcpy(copy, bad.bytes, bad.length);
            exif_write(copy, bad.length, none);
            exif_write(copy, i, none);
            free(copy);
            ((uint8_t *)bad.mutableBytes)[i] = was;
        }
        fclose(none);

        NSDictionary *made = make(root, @"Ä Photo.jpg", @"100", @"", root, @"Ä Photo Small", @"new"), *again = make(root, @"Ä Photo.jpg", @"100", @"png", root, @"Ä Photo Small", @"new"), *third = make(root, @"Ä Photo.jpg", @"100", @"", root, @"Ä Photo Small", @"new");
        check([made[@"file"] isEqual:[root stringByAppendingPathComponent:@"Ä Photo Small.jpg"]] && [made[@"width"] intValue] == 50 && [made[@"height"] intValue] == 100, "a smaller copy is not where or what it should be");
        check([again[@"file"] hasSuffix:@"Ä Photo Small.png"] && [third[@"file"] hasSuffix:@"Ä Photo Small 2.jpg"], "a second copy did not get a name of its own");
        check([[NSData dataWithContentsOfFile:path] isEqual:all], "the original was changed");
        // Turned right side up, what was on the left is on top.
        check(corner(made[@"file"]) >> 16 > 200, "a copy is not the right way up");
        check(!look(root, @"Ä Photo Small.jpg")[@"GPS"], "a copy says where it was taken");
        check([make(root, @"Ä Photo.jpg", @"5000", @"", root, @"Large", @"new")[@"width"] intValue] == 200, "a copy is larger than the original");
        check([make(root, @"Ä Photo.jpg", @"0", @"heic", kept, @"one.heic", @"")[@"format"] isEqual:@"heic"] && make(root, @"Ä Photo.jpg", @"0", @"", kept, @"one.heic", @"") && [fs fileExistsAtPath:[kept stringByAppendingPathComponent:@"one.heic"]], "a copy in kept was not made, or not a second time");

        // A small file can say that it is larger than the memory. Each dot has two bytes here.
        [huge_picture(1000, 1000) writeToFile:[root stringByAppendingPathComponent:@"fits.png"] atomically:YES];
        [huge_picture(8000, 8000) writeToFile:[root stringByAppendingPathComponent:@"huge.png"] atomically:YES];
        check(look(root, @"fits.png") && make(root, @"fits.png", @"50", @"", kept, @"fits.png", @""), "a picture with 16 bits was not taken");
        check([look(root, @"huge.png")[@"width"] intValue] == 8000 && !make(root, @"huge.png", @"50", @"", kept, @"huge.png", @""), "a picture that fills the memory was unpacked, or not even looked at");

        // Out of its folder it reads and writes nothing.
        for (NSString *dir in @[g_own, others.stringByDeletingLastPathComponent]) [all writeToFile:[dir stringByAppendingPathComponent:@"kept/a.jpg"] atomically:YES];
        check(look(g_own, @"kept/a.jpg") && !look(others, @"a.jpg") && !look(ours, @"extensions/other/kept/a.jpg"), "of Bloodcast's folder it reads more than its own pictures");
        symlink(path.fileSystemRepresentation, [kept stringByAppendingPathComponent:@"link.jpg"].fileSystemRepresentation);
        symlink("/etc", [kept stringByAppendingPathComponent:@"out"].fileSystemRepresentation);
        [@"no picture" writeToFile:[root stringByAppendingPathComponent:@"text.jpg"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        for (NSString *way in @[@"link.jpg", @"out/hosts", @"../Ä Photo.jpg", @"", @"/etc/hosts", @"nothing.jpg"]) check(!look(kept, way), "a picture outside was read");
        check(!look(root, @"text.jpg") && !look(root, @"kept"), "something that is no picture was taken for one");
        for (NSString *name in @[@"../x.jpg", @".hidden", @"a/b", @""]) check(!make(root, @"Ä Photo.jpg", @"10", @"", kept, name, @""), "a copy got a name that leads elsewhere");
        check(!make(root, @"Ä Photo.jpg", @"10", @"", kept, @"link.jpg", @"") && !make(root, @"Ä Photo.jpg", @"10", @"webp", kept, @"a.webp", @""), "a copy went over a link, or became something unknown");
        check([[NSData dataWithContentsOfFile:path] isEqual:all], "the original was changed in the end");
        for (NSString *name in [fs contentsOfDirectoryAtPath:root error:nil]) check(![name hasPrefix:@".bloodcast-"], "something half made was left");
        for (NSString *dir in @[root, ours]) [fs removeItemAtPath:dir error:nil];
    }
    if (!g_failed) puts("altered ok");
    return g_failed;
}
