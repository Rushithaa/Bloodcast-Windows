// Checks that a download ends at its limit, also when the server never says how much it sends. Nothing goes over the network: the server
// is made up.
#import "../../native/mac/shared.h"
#import "../../native/mac/upload.h"
#include <objc/runtime.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include "stand_ins.inc"
#include "../../native/kept_picture.inc"
#include "../../native/drawn_picture.inc"
#include "../../native/same_site.h"

uint64_t bloodcast_trash(const uint8_t *path, size_t n) { (void)path, (void)n; return 0; }

uint64_t bloodcast_market_index(const uint8_t *bytes, size_t size, uint64_t arm) {
    (void)bytes, (void)size, (void)arm;
    return 0;
}

uint64_t bloodcast_market_names(const uint8_t *bytes, size_t size, uint64_t arm) { return bloodcast_market_index(bytes, size, arm); }

static _Atomic long g_sent, g_stops;
enum { PART = 1 << 16, ENDS = 32 << 20 };

// Whom it was asked for and what for, with the secret when that came along.
static NSMutableArray<NSString *> *g_asked;

// Where what an extension asks for was moved to.
static NSDictionary *moves(void) {
    return @{@"/slash": @"https://made.up/slash/", @"/slash/": @"https://made.up:443/small", @"/away": @"https://else.where/small", @"/sub": @"https://www.made.up/small", @"/open": @"http://made.up/small",
        @"/port": @"https://made.up:444/small", @"/login": @"https://made.up@else.where/small", @"/chain": @"https://made.up/away", @"/round": @"https://made.up/round",
        @"/1": @"https://made.up/2", @"/2": @"https://made.up/3", @"/3": @"https://made.up/4", @"/4": @"https://made.up/5", @"/5": @"https://made.up/small"};
}

// The page of a site that moved something. It is sent only when nobody goes on from there: both at once would be a race.
static void (^g_page)(void);
static void (*g_follow)(id, SEL, NSURLSession *, NSURLSessionTask *, NSHTTPURLResponse *, NSURLRequest *, void (^)(NSURLRequest *));
static void follow(id self, SEL name, NSURLSession *session, NSURLSessionTask *task, NSHTTPURLResponse *response, NSURLRequest *next, void (^go)(NSURLRequest *)) {
    void (^page)(void) = g_page;
    g_follow(self, name, session, task, response, next, ^(NSURLRequest *to) { go(to); if (!to) page(); });
}

// Its address tells what it does: /small, /long says how much it is, /endless does not, /gone and /plain.
@interface MadeUpServer : NSURLProtocol { _Atomic bool _over; }
@end
@implementation MadeUpServer
- (void)moveTo:(NSString *)address code:(NSInteger)code {
    NSHTTPURLResponse *r = [[NSHTTPURLResponse alloc] initWithURL:self.request.URL statusCode:code HTTPVersion:@"HTTP/1.1" headerFields:@{@"Location": address}];
    g_page = ^{
        [self.client URLProtocol:self didReceiveResponse:r cacheStoragePolicy:NSURLCacheStorageNotAllowed];
        [self.client URLProtocolDidFinishLoading:self];
    };
    [self.client URLProtocol:self wasRedirectedToRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:address]] redirectResponse:r];
}
+ (BOOL)canInitWithRequest:(NSURLRequest *)r { (void)r; return YES; }
+ (NSURLRequest *)canonicalRequestForRequest:(NSURLRequest *)r { return r; }
- (void)startLoading {
    NSString *what = self.request.URL.path, *moved = moves()[[self.request.URL.absoluteString hasSuffix:@"slash/"] ? @"/slash/" : what];
    @synchronized(MadeUpServer.class) { [g_asked addObject:[NSString stringWithFormat:@"%@ %@ %@", self.request.HTTPMethod, self.request.URL.absoluteString, [self.request valueForHTTPHeaderField:@"Authorization"]]]; }
    if (moved) { [self moveTo:moved code:301]; return; }
    BOOL noLength = [what isEqual:@"/endless"] || [what isEqual:@"/refused"] || [what isEqual:@"/three"];
    long all = [what isEqual:@"/small"] || [what isEqual:@"/plain"] || [what isEqual:@"/gone"] ? 1000 : [what isEqual:@"/three"] ? 3 * PART : ENDS;
    NSDictionary *letters = @{@"/named": @"text/html; charset=ISO-8859-15", @"/inside": @"text/html", @"/utf8": @"text/plain; charset=latin1", @"/unknown": @"text/plain; charset=nonsense", @"/picture": @"image/png"};
    if (letters[what]) {
        NSData *said = [what isEqual:@"/utf8"] ? [@"é€" dataUsingEncoding:NSUTF8StringEncoding] : [NSData dataWithBytes:"<meta charset='iso-8859-15'>\xA4\xE9" length:30];
        [self.client URLProtocol:self didReceiveResponse:[[NSHTTPURLResponse alloc] initWithURL:self.request.URL statusCode:200 HTTPVersion:@"HTTP/1.1" headerFields:@{@"Content-Type": letters[what]}] cacheStoragePolicy:NSURLCacheStorageNotAllowed];
        [self.client URLProtocol:self didLoadData:said];
        [self.client URLProtocolDidFinishLoading:self];
        return;
    }
    if ([what isEqual:@"/moved"]) { [self moveTo:@"https://else.where/small" code:302]; return; }
    NSURL *url = [what isEqual:@"/plain"] ? [NSURL URLWithString:@"http://made.up/plain"] : self.request.URL;
    NSHTTPURLResponse *r = [[NSHTTPURLResponse alloc] initWithURL:url statusCode:[what isEqual:@"/gone"] || [what isEqual:@"/refused"] ? 404 : 200 HTTPVersion:@"HTTP/1.1"
                                                     headerFields:noLength ? @{} : @{@"Content-Length": @(all).stringValue}];
    [self.client URLProtocol:self didReceiveResponse:r cacheStoragePolicy:NSURLCacheStorageNotAllowed];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
        for (long at = 0; at < all && !self->_over; at += PART) {
            [self.client URLProtocol:self didLoadData:[NSMutableData dataWithLength:(NSUInteger)MIN(PART, all - at)]];
            g_sent += MIN(PART, all - at);
            usleep(500);
        }
        if (!self->_over) [self.client URLProtocolDidFinishLoading:self];
    });
}
- (void)stopLoading { _over = true, g_stops++; }
@end

static NSURLSessionConfiguration *(*g_plain)(id, SEL);
static NSMutableArray<NSURLSessionConfiguration *> *g_ways;
static NSURLSessionConfiguration *made_up(id self, SEL name) {
    NSURLSessionConfiguration *how = g_plain(self, name);
    [g_ways addObject:how];
    how.protocolClasses = @[MadeUpServer.class];
    return how;
}

// How many bytes came, or -1.
static long get(NSString *what, NSUInteger most) {
    __block long n = -2;
    g_sent = 0;
    bloodcast_fetch([@"https://made.up" stringByAppendingString:what], @"*/*", most, ^(NSData *data) { n = data ? (long)data.length : -1; });
    for (int i = 0; i < 500 && n == -2; i++) [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    return n;
}
static int g_failed;
static void check(BOOL ok, const char *what) { if (!ok) { printf("fetch: %s\n", what); g_failed = 1; } }

// What extensions want: what the server said when it hands nothing over, and nothing from elsewhere.
static void check_wanted(void) {
    __block int left = 3;
    __block NSString *all = @"";
    for (NSString *what in @[@"small", @"gone", @"moved"])
        bloodcast_fetch_for([NSURLRequest requestWithURL:[NSURL URLWithString:[@"https://made.up/" stringByAppendingString:what]]], 5000, ^(NSData *data, NSInteger said) {
            all = [all stringByAppendingFormat:@"%@ %ld %ld, ", what, data ? (long)data.length : -1, (long)said];
            left--;
        });
    for (int i = 0; i < 500 && left; i++) [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    for (NSString *one in @[@"small 1000 200, ", @"gone -1 404, ", @"moved -1 30"]) check([all containsString:one], "what extensions want did not come as it should");
    __block NSData *picture;
    bloodcast_fetch_picture(@"https://made.up/slash", ^(NSData *data) { picture = data ?: NSData.data; });
    for (int i = 0; i < 500 && !picture; i++) [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    check(picture.length == 1000, "a picture that its site moved did not come");
}

// An extension goes on to where its site moved something, with all that it said, and nowhere else.
static void check_moves(void) {
    NSString *(^ask)(NSString *, NSString *, NSString *) = ^(NSString *method, NSString *path, NSString *more) {
        g_asked = [NSMutableArray array];
        NSMutableURLRequest *r = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:[@"https://made.up" stringByAppendingString:path]]];
        r.HTTPMethod = method;
        [r setValue:@"secret" forHTTPHeaderField:@"Authorization"];
        __block NSString *said;
        bloodcast_ask_for(r, nil, 5000, more, ^(NSData *data, NSInteger code, NSString *head) { said = [NSString stringWithFormat:@"%ld %ld %@", (long)code, data ? (long)data.length : -1, head]; });
        for (int i = 0; i < 500 && !said; i++) [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
        return said;
    };
    check([ask(@"GET", @"/slash", @"") isEqual:@"200 1000 "] && [g_asked isEqual:@[@"GET https://made.up/slash secret", @"GET https://made.up/slash/ secret", @"GET https://made.up:443/small secret"]], "what was moved on the same site did not come, or not with what was said");
    check([ask(@"HEAD", @"/slash", @"") hasPrefix:@"200"] && [g_asked.lastObject hasPrefix:@"HEAD"], "a question for the headers became another one");
    check([ask(@"GET", @"/1", @"refusal") isEqual:@"200 1000 "] && g_asked.count == 6, "five moves were too many");
    check([ask(@"GET", @"/round", @"") hasPrefix:@"301 "] && g_asked.count == 6, "a site that leads in a circle was followed on and on");
    for (NSString *path in @[@"/away", @"/sub", @"/open", @"/port", @"/login"]) check([ask(@"GET", path, @"") hasPrefix:@"301 "] && g_asked.count == 1, [@"it was led away by " stringByAppendingString:path].UTF8String);
    check([ask(@"GET", @"/chain", @"") hasPrefix:@"301 "] && [g_asked.lastObject isEqual:@"GET https://made.up/away secret"], "it was led away in two steps");
    check([ask(@"POST", @"/slash", @"") hasPrefix:@"301 "] && g_asked.count == 1, "something was sent a second time");
    check([ask(@"GET", @"/slash", @"header location") hasPrefix:@"301 "] && g_asked.count == 1, "who asks where it was moved to did not hear it");

    check(same_site("http://192.168.1.7:8080/a", "http://192.168.1.7:8080") && same_site("https://A.example?x", "HTTPS://a.example:443/b") && same_site("http://[::1]:80/", "http://[::1]/x"), "one site was taken for two");
    for (NSString *bad in @[@"https://a.example.evil.example/", @"https://a.example@evil.example/", @"https://a.example\\@evil.example/", @"https://a.example:443@evil.example/", @"https://a.example./", @"https://a.exampl/", @"https://", @"https:///a.example/", @"//a.example/", @"http://a.example:443/", @"https://a.example:4430/", @"https://a%2eexample/", @"https://a.example\t.evil.example/", @"ftp://a.example/", @""])
        check(!same_site("https://a.example/x", bad.UTF8String), [@"taken for the same site: " stringByAppendingString:bad].UTF8String);
    check(!same_site("http://lamp:8080/", "http://lamp:8081/") && !same_site("http://lamp/", "https://lamp/"), "another port at home was taken for the same");
}

// What goes into a file is written while it comes, and is nothing that is handed over. A refusal does not end up in it.
static void check_into(void) {
    char path[] = "/tmp/bloodcast-into-XXXXXX";
    int fd = mkstemp(path);
    unlink(path);
    long (^get)(NSString *, NSUInteger) = ^(NSString *what, NSUInteger most) {
        __block long said = -1;
        ftruncate(fd, 0), lseek(fd, 0, SEEK_SET);
        NSString *more = [NSString stringWithFormat:@"refusal\ninto %d", fd];
        bloodcast_ask_for([NSMutableURLRequest requestWithURL:[NSURL URLWithString:[@"https://made.up/" stringByAppendingString:what]]], nil, most, more, ^(NSData *data, NSInteger code, NSString *head) { (void)head, said = data.length ? 0 : code; });
        for (int i = 0; i < 500 && said < 0; i++) [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
        return said;
    };
    struct stat st;
    check(get(@"small", 5000) == 200 && !fstat(fd, &st) && st.st_size == 1000, "what goes into a file was not written, or was handed over too");
    get(@"endless", 1 << 20);
    check(!fstat(fd, &st) && st.st_size > 0 && st.st_size <= 1 << 20, "more was written than may come");
    __block long kept = -2;
    ftruncate(fd, 0), lseek(fd, 0, SEEK_SET);
    NSString *more = [NSString stringWithFormat:@"refusal\ninto %d", fd];
    bloodcast_ask_for([NSMutableURLRequest requestWithURL:[NSURL URLWithString:@"https://made.up/three"]], nil, 2 * PART, more, ^(NSData *data, NSInteger code, NSString *head) { (void)code, (void)head, kept = data ? (long)data.length : -1; });
    for (int i = 0; i < 500 && kept == -2; i++) [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    check(kept == -1, "what is longer than the file was kept in memory");
    get(@"gone", 5000);
    check(!fstat(fd, &st) && !st.st_size, "a refusal ended up in the file");
    close(fd);
}

// What is said with a refusal is short.
static void check_refusals(void) {
    for (NSString *what in @[@"gone", @"refused"]) {
        __block long n = -2;
        g_sent = 0;
        bloodcast_ask_for([NSMutableURLRequest requestWithURL:[NSURL URLWithString:[@"https://made.up/" stringByAppendingString:what]]], nil, 16 << 20, @"refusal", ^(NSData *data, NSInteger code, NSString *head) { (void)code, (void)head, n = data ? (long)data.length : -1; });
        for (int i = 0; i < 500 && n == -2; i++) [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
        check([what isEqual:@"gone"] ? n == 1000 : n == -1 && g_sent < 8 << 20, "a refusal did not come, or went on and on");
    }
}

// What a site says in letters of its own comes in ours, and what is no text stays as it is.
static void check_letters(void) {
    NSData *(^said)(NSString *, NSString *) = ^(NSString *path, NSString *more) {
        __block NSData *all;
        bloodcast_ask_for([NSMutableURLRequest requestWithURL:[NSURL URLWithString:[@"https://made.up/" stringByAppendingString:path]]], nil, 1000, more, ^(NSData *data, NSInteger code, NSString *head) { (void)code, (void)head, all = data ?: NSData.data; });
        for (int i = 0; i < 500 && !all; i++) [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
        return all;
    };
    for (NSString *path in @[@"named", @"inside"]) {
        NSString *text = [[NSString alloc] initWithData:said(path, @"text") encoding:NSUTF8StringEncoding];
        check([text hasSuffix:@">€é"], "what was written in other letters was not turned into ours");
        check(said(path, @"").length == 30, "what is kept as a file was changed");
    }
    check([[[NSString alloc] initWithData:said(@"utf8", @"text") encoding:NSUTF8StringEncoding] isEqual:@"é€"], "a site that says the wrong name was believed");
    check(said(@"unknown", @"text").length == 30 && said(@"picture", @"text").length == 30, "something that nobody can read was changed");
}

static void check_pictures(void) {
    for (NSString *path in @[@"small", @"moved", @"endless"]) {
        __block NSInteger length = -2;
        bloodcast_fetch_picture([@"https://made.up/" stringByAppendingString:path], ^(NSData *data) {
            length = data ? (NSInteger)data.length : -1;
        });
        for (int i = 0; i < 500 && length == -2; i++) [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
        check(length == ([path isEqual:@"small"] ? 1000 : -1), "a picture left its site or went over the limit");
    }
    NSString *root = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    NSString *dir = [root stringByAppendingPathComponent:@"kept"];
    NSFileManager *fs = NSFileManager.defaultManager;
    check([fs createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil], "could not make a folder");
    [@"one" writeToFile:[dir stringByAppendingPathComponent:@"sample"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
    [@"two" writeToFile:[root stringByAppendingPathComponent:@"other"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
    check(!symlink("../other", [dir stringByAppendingPathComponent:@"link"].fileSystemRepresentation), "could not make a link");
    check(!symlink("..", [dir stringByAppendingPathComponent:@"out"].fileSystemRepresentation), "could not link a directory");
    check(!mkfifo([dir stringByAppendingPathComponent:@"fifo"].fileSystemRepresentation, 0600), "could not make a pipe");
    for (NSString *file in @[@"sample", @"link", @"out/other", @"../other", @"fifo"]) {
        size_t size = 0;
        int fd = kept_picture([NSString stringWithFormat:@"%@\n%@", dir, file].fileSystemRepresentation, &size);
        check([file isEqual:@"sample"] ? fd >= 0 && size == 3 : fd < 0, "a picture must be a regular file inside kept");
        if (fd >= 0) close(fd);
    }
    [fs removeItemAtPath:root error:nil];
}

static bool drawing(const char *text) { return is_drawing((const uint8_t *)text, strlen(text)); }

// A drawing of `count` parts, each of which shows the one before it `many` times.
static NSString *nested(int count, int many) {
    NSMutableString *all = [@"<svg viewBox='0 0 9 9'><mask id='m0'><rect width='9' height='9'/></mask>" mutableCopy];
    for (int i = 1; i <= count; i++) {
        [all appendFormat:@"<mask id='m%d'>", i];
        for (int k = 0; k < many; k++) [all appendFormat:@"<rect width='9' height='9' mask='url(#m%d)'/>", i - 1];
        [all appendString:@"</mask>"];
    }
    return [all stringByAppendingFormat:@"<rect mask='url(#m%d)'/></svg>", count];
}
static NSString *times(int many, NSString *what) { return [@"" stringByPaddingToLength:what.length * (NSUInteger)many withString:what startingAtIndex:0]; }

// Nobody can stop one that is being drawn, so none may take long.
static void check_long_drawings(void) {
    check(!drawing(nested(9, 8).UTF8String) && !drawing(nested(12, 2).UTF8String), "a drawing without an end was taken");
    check(drawing(nested(3, 2).UTF8String), "one with a few masks was not");
    for (NSString *bad in @[@"<filter id='f'/>", @"<x:filter id='f'/>", @"<image href='data:image/png;base64,AAAA'/>", @"<g fill='u&#114;l(#m)'/>", @"<style>g{mask:\\75rl(#m)}</style>"])
        check(!drawing([NSString stringWithFormat:@"<svg>%@</svg>", bad].UTF8String), "one with something heavy in it was taken");
    NSString *shade = @"<linearGradient id=\"a\"><stop/></linearGradient>", *mask = @"<mask id=\"m\"><g/></mask>";
    check(drawing([NSString stringWithFormat:@"<svg>%@%@</svg>", shade, times(400, @"<path fill=\"url(#a)\"/>")].UTF8String), "many shapes with one shade were not taken");
    check(!drawing([NSString stringWithFormat:@"<svg>%@<mask id=\"a\"/>%@</svg>", shade, times(400, @"<path fill=\"url(#a)\"/>")].UTF8String), "a mask went by the name of a shade");
    check(drawing([NSString stringWithFormat:@"<svg><style>.a, .b{mask:url(#m)}</style>%@<g class=\"a\"/>%@</svg>", mask, times(400, @"<g/>")].UTF8String), "a style for one shape was not taken");
    check(!drawing([NSString stringWithFormat:@"<svg><style>.a g{mask:url(#m)}</style>%@<g class=\"a\">%@</g></svg>", mask, times(400, @"<g/>")].UTF8String), "a style for all shapes was");
    check(is_like_drawing((const uint8_t *)"\n<x", 3) && is_like_drawing((const uint8_t *)"\x1F\x8B..", 4) && is_like_drawing((const uint8_t *)"\xFF\xFE<\0", 4), "one that hides was not seen");
    check(!is_like_drawing((const uint8_t *)"\xFF\xD8\xFF", 3) && !is_like_drawing((const uint8_t *)"\x89PNG", 4) && !is_like_drawing((const uint8_t *)"GIF8", 4), "a photo was taken for a drawing");
}

// What is a drawing, and which of them are signs in one color.
static void check_drawings(void) {
    check(drawing("\n<?xml version=\"1.0\"?><!-- made by hand --><svg></svg>") && drawing("<svg viewBox=\"0 0 1 1\"/>"), "a drawing was not seen as one");
    check(!drawing("\x89PNG <svg") && !drawing("<html></html>") && !drawing("<!DOCTYPE svg [<!ENTITY a \"aa\">]><svg>&a;</svg>") && !drawing(""), "something else was taken for a drawing");
    uint8_t black[] = { 0, 0, 0, 255, 0, 0, 0, 0, 200, 0, 0, 20 }, red[] = { 200, 0, 0, 255, 0, 0, 0, 0, 0, 0, 0, 0 }, none[12] = {};
    check(is_sign(black, 3) && !is_sign(red, 3) && !is_sign(none, 3), "a sign in one color was not told from a picture");
    uint8_t full[4 * 4 * 4], ring[4 * 4 * 4];
    for (int i = 0; i < 16; i++) for (int k = 0; k < 4; k++) full[i * 4 + k] = 255, ring[i * 4 + k] = k == 3 && !(i == 5 || i == 6 || i == 9 || i == 10) ? 255 : 0;
    check(is_mark(ring, 4, 4) && !is_mark(full, 4, 4) && !is_mark(red, 3, 1), "a sign made of points was not told from a white picture");
    check(corner_of(6, 22, 22) == 6 && corner_of(6, 180, 60) == 6 && corner_of(6, 22, 14.7) < 3 && corner_of(0, 22, 22) == 0, "a flag has the corners of an icon");
    in_ink(black, 2, 0x102030);
    check(black[0] == 0x10 && black[2] == 0x30 && black[3] == 255 && black[4] == 0 && black[7] == 0, "a sign did not get its ink");
}

int main(void) {
    @autoreleasepool {
        g_ways = [NSMutableArray array];
        g_plain = (void *)method_setImplementation(class_getClassMethod(NSURLSessionConfiguration.class, @selector(ephemeralSessionConfiguration)), (IMP)made_up);
        g_follow = (void *)method_setImplementation(class_getInstanceMethod(NSClassFromString(@"BloodcastFetch"), @selector(URLSession:task:willPerformHTTPRedirection:newRequest:completionHandler:)), (IMP)follow);
        check(get(@"/small", 1000) == 1000, "what is as long as it may be did not come");
        check(get(@"/small", 999) == -1, "more came than was asked for");
        check(get(@"/gone", 5000) == -1, "a page that says that there is none was taken for it");
        check(get(@"/plain", 5000) == -1, "something came without encryption");
        check(get(@"/long", 1 << 20) == -1 && g_sent < 8 << 20, "a server that says how much it sends was listened to");
        check(get(@"/endless", 1 << 20) == -1 && g_sent < 8 << 20, "a server that sends on and on was listened to");
    }
    @autoreleasepool { check_wanted(); check_moves(); check_into(); check_refusals(); check_letters(); check_pictures(); check_drawings(); check_long_drawings(); }
    for (NSURLSessionConfiguration *how in g_ways) check(!how.HTTPShouldSetCookies && !how.URLCache, "cookies or pages are kept");
    check(g_ways.count == 2, "not every way to the web was looked at");
    if (!g_failed) puts("fetch ok");
    return g_failed;
}
