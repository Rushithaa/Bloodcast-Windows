// make-icon BODY.png SIZE OUT.png: place a full-bleed icon on a SIZE pixel canvas with the margin and
// shadow that macOS expects of an .icns.
#import <AppKit/AppKit.h>

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 4) return 2;
        NSBitmapImageRep *body = [NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:@(argv[1])]];
        size_t size = (size_t)atoi(argv[2]);
        if (!body || !size) return 1;
        CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef c = CGBitmapContextCreate(NULL, size, size, 8, 0, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
        double unit = size / 1024.0, side = body.pixelsWide, at = (size - side) / 2;
        CGColorRef shade = CGColorCreateSRGB(0, 0, 0, 0.3);
        CGContextSetShadowWithColor(c, CGSizeMake(0, -10 * unit), 24 * unit, shade);
        CGContextDrawImage(c, CGRectMake(at, at, side, side), body.CGImage);
        NSBitmapImageRep *out = [[NSBitmapImageRep alloc] initWithCGImage:CGBitmapContextCreateImage(c)];
        NSData *png = [out representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        return [png writeToFile:@(argv[3]) atomically:YES] ? 0 : 1;
    }
}
