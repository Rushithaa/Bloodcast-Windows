// The opening on a Mac: a clear window over the whole screen, which the shader of ../opening.inc draws by itself with
// Metal. All of it is there only while it plays.
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <malloc/malloc.h>
#include "shared.h"
#include "../opening.inc"

uint64_t bloodcast_draw_icon(uint64_t kind, uint64_t wait, float box, float pt, float scale, uint32_t ink, const uint8_t *name, size_t name_len, uint8_t *out, size_t cap);

// --- The words

struct Paper { uint8_t *rgba; size_t w, h; float scale; CGContextRef on; bool light; };

static CTLineRef line_of(NSString *text, float pt, int face, CGColorRef ink) {
    int role = face == FACE_PLAIN ? pt < 13 ? TYPE_NOTE : TYPE_TEXT : face == FACE_MIDDLE ? TYPE_TITLE : pt < 17 ? TYPE_LABEL : TYPE_LARGE;
    NSMutableDictionary *how = [@{ NSFontAttributeName: bloodcast_font(pt, role) } mutableCopy];
    if (ink) how[(id)kCTForegroundColorAttributeName] = (__bridge id)ink;
    return CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)[[NSAttributedString alloc] initWithString:text attributes:how]);
}

static float words_width(const char *text, size_t len, float pt, int face) {
    CTLineRef line = line_of(bloodcast_text_of((const uint8_t *)text, len) ?: @"", pt, face, NULL);
    float w = (float)CTLineGetTypographicBounds(line, NULL, NULL, NULL);
    CFRelease(line);
    return w;
}

static float paper_words(Paper *p, const char *text, float x, float baseline, float pt, int face, float a, int side, float room) {
    NSString *words = @(text);
    if (!words.length) return 0;
    CGColorRef ink = CGColorCreateSRGB(p->light ? 0.06 : 1, p->light ? 0.06 : 1, p->light ? 0.06 : 1, a);
    CTLineRef line = line_of(words, pt, face, ink);
    double w = CTLineGetTypographicBounds(line, NULL, NULL, NULL);
    if (w > room) {
        CTLineRef dots = line_of(@"…", pt, face, ink), cut = CTLineCreateTruncatedLine(line, room, kCTLineTruncationEnd, dots);
        CFRelease(dots);
        if (cut) {
            CFRelease(line);
            line = cut;
            w = CTLineGetTypographicBounds(line, NULL, NULL, NULL);
        }
    }
    CGContextSetTextPosition(p->on, x - (side == 1 ? w : side == 2 ? w / 2 : 0), (double)p->h / p->scale - baseline);
    CTLineDraw(line, p->on);
    CFRelease(line);
    CGColorRelease(ink);
    return (float)w;
}

static void paper_icon(Paper *p, uint64_t kind, const char *name, float pt, uint32_t ink, float x, float y, float box) {
    size_t side = (size_t)lroundf(box * p->scale);
    NSMutableData *px = [NSMutableData dataWithLength:side * side * 4];
    uint64_t got = bloodcast_draw_icon(kind, 80, box, pt, p->scale, ink, (const uint8_t *)name, strlen(name), px.mutableBytes, px.length);
    if (!got || got == UINT64_MAX) return;
    CGContextFlush(p->on);
    const long left = lroundf(x * p->scale - (float)side / 2), top = lroundf(y * p->scale - (float)side / 2);
    for (size_t i = 0; i < side * side; i++) {
        const uint8_t *from = (const uint8_t *)px.bytes + i * 4;
        long to_x = left + (long)(i % side), to_y = top + (long)(i / side);
        if (to_x < 0 || to_y < 0 || to_x >= (long)p->w || to_y >= (long)p->h) continue;
        uint8_t *to = p->rgba + ((size_t)to_y * p->w + (size_t)to_x) * 4;
        for (int k = 0; k < 4; k++) to[k] = (uint8_t)((k < 3 ? from[k] * from[3] / 255 : from[3]) + to[k] * (255 - from[3]) / 255);
    }
}

static uint8_t *paper_pixels(Paper *p) { return CGContextFlush(p->on), p->rgba; }

// --- The graphics

// What Metal needs around the shader that both systems share.
static const char k_head[] =
    "#include <metal_stdlib>\n"
    "using namespace metal;\n"
    "typedef float2 vec2;\n"
    "typedef float3 vec3;\n"
    "typedef float4 vec4;\n"
    "struct Look { float4 u[22]; float4 size; };\n"
    "struct Scene {\n"
    "constant float4 *u;\n"
    "float2 size;\n"
    "texture2d<float> liquid_in;\n"
    "texture2d<float> words_in;\n"
    "vec4 field_at(vec2 at) { constexpr sampler s(filter::linear, address::clamp_to_edge); return liquid_in.sample(s, at, level(0.0)); }\n"
    "vec4 paper_at(vec2 at) { constexpr sampler s(filter::linear, address::clamp_to_edge); return words_in.sample(s, at / size, level(0.0)); }\n";
static const char k_foot[] =
    "\n};\n"
    "vertex float4 opening_corner(uint i [[vertex_id]]) { return float4(i == 1 ? 3.0 : -1.0, i == 2 ? 3.0 : -1.0, 0.0, 1.0); }\n"
    "fragment float4 opening_pixel(float4 at [[position]], constant Look &look [[buffer(0)]], texture2d<float> liquid_in [[texture(0)]], texture2d<float> words_in [[texture(1)]]) {\n"
    "    Scene s = { look.u, look.size.xy, liquid_in, words_in };\n"
    "    return s.paint(at.xy / look.u[0].z, fract(52.9829189 * fract(dot(at.xy, float2(0.06711056, 0.00583715)))));\n"
    "}\n";
_Static_assert(UNIFORMS == 22, "the shader has as many");

@interface BloodcastStage : NSPanel
@end
@implementation BloodcastStage
- (BOOL)canBecomeKeyWindow { return YES; }
@end

// One picture of the liquid for each that may be on its way to the screen.
#define AHEAD 3

@interface BloodcastOpening : NSObject {
@public
    Opening *o;
    BloodcastStage *stage;
    NSVisualEffectView *haze;
    CAMetalLayer *layer;
    id<MTLCommandQueue> queue;
    id<MTLRenderPipelineState> how;
    id<MTLTexture> liquid[AHEAD], words;
    dispatch_semaphore_t free_ones;
    int turn;
    float scale;
}
@end
@implementation BloodcastOpening
- (void)dealloc { opening_free(o); }
@end

static BloodcastOpening *g_opening;

static id<MTLTexture> make_words(BloodcastOpening *of, id<MTLDevice> device) {
    Opening *o = of->o;
    // Metal takes pictures of 16384 pixels on every Mac that runs this.
    o->paper_scale = fminf(of->scale * 1.75f, 12000 / fmaxf(o->paper_w, o->paper_h));
    Paper p = { NULL, (size_t)ceilf(o->paper_w * o->paper_scale), (size_t)ceilf(o->paper_h * o->paper_scale), o->paper_scale, NULL, o->light };
    p.rgba = calloc(p.w * p.h, 4);
    if (!p.rgba) return nil;
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    p.on = CGBitmapContextCreate(p.rgba, p.w, p.h, 8, p.w * 4, space, (uint32_t)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(space);
    if (!p.on) { free(p.rgba); return nil; }
    CGContextScaleCTM(p.on, p.scale, p.scale);
    CGContextSetTextMatrix(p.on, CGAffineTransformIdentity);
    // Letters on glass have no color at their edges.
    CGContextSetShouldSmoothFonts(p.on, false);
    opening_draw_words(o, &p);
    CGContextRelease(p.on);
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:p.w height:p.h mipmapped:NO];
    d.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> t = [device newTextureWithDescriptor:d];
    [t replaceRegion:MTLRegionMake2D(0, 0, p.w, p.h) mipmapLevel:0 withBytes:p.rgba bytesPerRow:p.w * 4];
    free(p.rgba);
    // The size in points of what the picture has, which is a little more than was asked for.
    o->paper_w = (float)p.w / p.scale;
    o->paper_h = (float)p.h / p.scale;
    return t;
}

// Has everything ready that draws. False where there is no Metal, or it does not take the shader.
static bool make_ready(BloodcastOpening *of) {
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device) return false;
    NSError *why = nil;
    NSString *source = [NSString stringWithFormat:@"%s%s%s", k_head, k_opening, k_foot];
    id<MTLLibrary> all = [device newLibraryWithSource:source options:nil error:&why];
    if (!all) { NSLog(@"bloodcast: the opening: %@", why); return false; }
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
    d.vertexFunction = [all newFunctionWithName:@"opening_corner"];
    d.fragmentFunction = [all newFunctionWithName:@"opening_pixel"];
    d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    of->how = [device newRenderPipelineStateWithDescriptor:d error:&why];
    of->queue = [device newCommandQueue];
    if (!of->how || !of->queue) { NSLog(@"bloodcast: the opening: %@", why); return false; }
    MTLTextureDescriptor *t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:FIELD_W height:FIELD_H mipmapped:NO];
    t.usage = MTLTextureUsageShaderRead;
    for (int i = 0; i < AHEAD; i++) if (!(of->liquid[i] = [device newTextureWithDescriptor:t])) return false;
    of->words = make_words(of, device);
    of->free_ones = dispatch_semaphore_create(AHEAD);
    of->layer = [CAMetalLayer layer];
    of->layer.device = device;
    of->layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    of->layer.opaque = NO;
    of->layer.framebufferOnly = YES;
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    of->layer.colorspace = space;
    CGColorSpaceRelease(space);
    return of->words != nil;
}

// Draws the next picture, once the screen has taken the last. False when nobody can see it.
static bool draw(BloodcastOpening *of) {
    Opening *o = of->o;
    id<CAMetalDrawable> to = [of->layer nextDrawable];
    if (!to) return false;
    make_field(o);
    OpeningLook look = opening_look(o, of->scale, 0);
    struct { OpeningLook look; float size[4]; } all = { look, { o->paper_w, o->paper_h, 0, 0 } };
    of->haze.alphaValue = clampf(look.v[1][2] / 0.65f, 0, 1);
    dispatch_semaphore_t free_ones = of->free_ones;
    dispatch_semaphore_wait(free_ones, DISPATCH_TIME_FOREVER);
    id<MTLTexture> liquid = of->liquid[of->turn];
    of->turn = (of->turn + 1) % AHEAD;
    if (o->there) [liquid replaceRegion:MTLRegionMake2D(0, 0, FIELD_W, FIELD_H) mipmapLevel:0 withBytes:o->field bytesPerRow:FIELD_W * 8];
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = to.texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLCommandBuffer> work = [of->queue commandBuffer];
    id<MTLRenderCommandEncoder> pen = [work renderCommandEncoderWithDescriptor:pass];
    [pen setRenderPipelineState:of->how];
    [pen setFragmentBytes:&all length:sizeof all atIndex:0];
    [pen setFragmentTexture:liquid atIndex:0];
    [pen setFragmentTexture:of->words atIndex:1];
    [pen drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [pen endEncoding];
    [work addCompletedHandler:^(id<MTLCommandBuffer> done) { (void)done; dispatch_semaphore_signal(free_ones); }];
    [work presentDrawable:to];
    [work commit];
    return true;
}

static void open_stage(BloodcastOpening *of, NSScreen *screen) {
    BloodcastStage *w = [[BloodcastStage alloc] initWithContentRect:screen.frame styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
    w.releasedWhenClosed = NO;
    w.opaque = NO;
    w.backgroundColor = NSColor.clearColor;
    w.hasShadow = NO;
    w.hidesOnDeactivate = NO;
    w.animationBehavior = NSWindowAnimationBehaviorNone;
    // Over the menu bar, because the drop comes out of the edge of the screen.
    w.level = NSPopUpMenuWindowLevel;
    w.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorStationary | NSWindowCollectionBehaviorIgnoresCycle;
    NSView *root = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, screen.frame.size.width, screen.frame.size.height)];
    // What is behind gets out of focus as it gets darker, or lighter.
    of->haze = [[NSVisualEffectView alloc] initWithFrame:root.bounds];
    of->haze.material = NSVisualEffectMaterialFullScreenUI;
    of->haze.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    of->haze.state = NSVisualEffectStateActive;
    of->haze.appearance = [NSAppearance appearanceNamed:of->o->light ? NSAppearanceNameAqua : NSAppearanceNameDarkAqua];
    of->haze.alphaValue = 0;
    [root addSubview:of->haze];
    NSView *film = [[NSView alloc] initWithFrame:root.bounds];
    film.layer = of->layer;
    film.wantsLayer = YES;
    of->layer.frame = root.bounds;
    of->layer.contentsScale = of->scale;
    of->layer.drawableSize = CGSizeMake(root.bounds.size.width * of->scale, root.bounds.size.height * of->scale);
    [root addSubview:film];
    film.accessibilityElement = NO;
    w.contentView = root;
    of->stage = w;
    [w makeKeyAndOrderFront:nil];
    [NSCursor setHiddenUntilMouseMoves:YES];
}

// Plays it up to when the search takes over, which is `right` and `down` from its middle. `text` is what opening.blood wrote. Returns 0 when
// it can't, 1 when it was seen, and 2 when it was cut short.
uint64_t bloodcast_opening(uint64_t light, float right, float down, const uint8_t *text, size_t len) {
    @autoreleasepool {
        NSWindow *search = bloodcast_palette_window();
        NSScreen *screen = search.screen ?: bloodcast_pointed_screen();
        if (g_opening || !search || !screen) return 0;
        const NSRect all = screen.frame, at = search.frame;
        BloodcastOpening *of = [BloodcastOpening new];
        of->scale = (float)screen.backingScaleFactor;
        of->o = opening_new(text, len, light, (float)all.size.width, (float)all.size.height, (float)(NSMidX(at) - NSMinX(all)) - right, (float)(NSMaxY(all) - NSMidY(at)) - down, right, down);
        if (!of->o || !make_ready(of)) return 0;
        [NSApp activateIgnoringOtherApps:YES];
        open_stage(of, screen);
        g_opening = of;
    }
    BloodcastOpening *of = g_opening;
    uint64_t result = 1;
    double last = CACurrentMediaTime();
    int unseen = 0;
    while (!opening_done(of->o) && result == 1) @autoreleasepool {
        for (NSEvent *e; (e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:NSDate.distantPast inMode:NSDefaultRunLoopMode dequeue:YES]);) {
            // Any key or click is from somebody who has seen enough.
            if (e.type == NSEventTypeKeyDown || e.type == NSEventTypeLeftMouseDown || e.type == NSEventTypeRightMouseDown) {
                if (!opening_cut(of->o)) result = 2;
            } else [NSApp sendEvent:e];
        }
        double now = CACurrentMediaTime();
        opening_go(of->o, (float)(now - last));
        last = now;
        // The screen may be asleep, and then nobody is there to see it.
        if (draw(of)) unseen = 0;
        else if (++unseen > 5) result = 2;
    }
    return result;
}

// Where the palette is among other windows, once the opening has left.
static NSInteger g_level = NSFloatingWindowLevel;
static bool g_leaving;

// The setup is a window like any other (1). The search floats over all apps, on every desktop (0).
void bloodcast_palette_plain(uint64_t on) {
    static NSWindowCollectionBehavior was;
    NSWindow *w = bloodcast_palette_window();
    if (!was) was = w.collectionBehavior;
    g_level = on ? NSNormalWindowLevel : NSFloatingWindowLevel;
    w.collectionBehavior = on ? NSWindowCollectionBehaviorMoveToActiveSpace | NSWindowCollectionBehaviorFullScreenNone : was;
    if (!g_leaving) w.level = g_level;
}

// The search is there now, and takes its place.
void bloodcast_opening_leaves(void) {
    BloodcastOpening *of = g_opening;
    if (!of) return;
    g_opening = nil;
    NSWindow *search = bloodcast_palette_window();
    g_leaving = true;
    search.level = of->stage.level + 1;
    of->stage.ignoresMouseEvents = YES;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *how) {
        how.duration = 0.6;
        how.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseInEaseOut];
        of->stage.animator.alphaValue = 0;
    } completionHandler:^{
        g_leaving = false;
        search.level = g_level;
        [of->stage orderOut:nil];
        // Its pictures are as large as the screen, and go when the size changes, not only when the last of it is let go.
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        of->layer.drawableSize = CGSizeMake(1, 1);
        [CATransaction commit];
        of->stage.contentView = nil;
        of->stage = nil;
        of->haze = nil;
        of->layer = nil;
        // AppKit may keep this block, and with it `of`, for as long as it likes.
        opening_free(of->o);
        of->o = NULL;
        for (int i = 0; i < AHEAD; i++) of->liquid[i] = nil;
        of->words = nil;
        of->how = nil;
        of->queue = nil;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{ malloc_zone_pressure_relief(NULL, 0); });
    }];
}
