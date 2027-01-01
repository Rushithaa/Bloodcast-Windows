// Gets something small from the web. A server that sends more than was asked for is cut off, so that it can't fill the memory.
#import "shared.h"
#import "upload.h"
#include "../charset.h"
#include "../same_site.h"
#include "../new_file.h"
#import <CommonCrypto/CommonDigest.h>
#import <Security/Security.h>

// One download. macOS calls it on a thread of its own, one call after another.
#define MOST_REFUSAL ((NSUInteger)64 << 10)
@interface BloodcastFetch : NSObject <NSURLSessionDataDelegate> {
@public
    NSMutableData *got;
    NSUInteger most;
    // Where it is written while it comes, in place of the memory, or -1, and how much that was.
    int into;
    NSUInteger wrote;
    // It takes no answer from anywhere else than where it asked.
    BOOL stays;
    // How often its site may still say that something was moved.
    int moves;
    // What the server said instead of handing it over, such as 404.
    NSInteger said;
    // What is sent from files.
    BloodcastUpload *upload;
    // What else is wanted, a line each, and the headers of the answer that are.
    NSArray<NSString *> *more;
    NSString *head;
    // What kind of thing the server says that it is, with the name of its letters.
    NSString *type;
    // The key of a device in the same network that vouches for itself, or "", and the certificate that was there instead.
    NSString *known;
    NSData *stranger;
    void (^done)(NSData *, NSInteger, NSString *);
}
@end

static NSString *heads(NSHTTPURLResponse *response, NSArray<NSString *> *more) {
    NSMutableString *all = [NSMutableString string];
    for (NSString *line in more) {
        NSString *name = [line hasPrefix:@"header "] ? [line substringFromIndex:7] : nil, *said = name ? [response valueForHTTPHeaderField:name] : nil;
        if (said.length && said.length < 8192) [all appendFormat:@"%@ %@\n", name, [[said componentsSeparatedByCharactersInSet:NSCharacterSet.controlCharacterSet] componentsJoinedByString:@" "]];
    }
    return all;
}

// What a site says in other letters than UTF-8, in UTF-8. What names none, or is no text, stays as it is.
static NSData *in_utf8(NSData *all, NSString *type) {
    char name[40];
    if (!all.length || is_utf8(all.bytes, all.length) || !is_textual(type.UTF8String ?: "")) return all;
    const char *said = type.UTF8String;
    if (!charset_in(said, strlen(said), name) && !charset_in(all.bytes, all.length, name)) return all;
    CFStringEncoding way = CFStringConvertIANACharSetNameToEncoding((__bridge CFStringRef)@(name));
    NSString *text = way == kCFStringEncodingInvalidId ? nil : [[NSString alloc] initWithData:all encoding:CFStringConvertEncodingToNSStringEncoding(way)];
    return [text dataUsingEncoding:NSUTF8StringEncoding] ?: all;
}

// The key of a device that is known, "" when it only is one, or nil.
static NSString *pinned(NSArray<NSString *> *more) {
    for (NSString *line in more) if ([line isEqualToString:@"pin"] || [line hasPrefix:@"pin "]) return line.length > 4 ? [line substringFromIndex:4] : @"";
    return nil;
}

// The open file that what comes is written to, or -1.
static int written_to(NSArray<NSString *> *more) {
    for (NSString *line in more) if ([line hasPrefix:@"into "]) return [line substringFromIndex:5].intValue;
    return -1;
}

@implementation BloodcastFetch
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task didReceiveChallenge:(NSURLAuthenticationChallenge *)challenge
    completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition, NSURLCredential *))go {
    (void)session, (void)task;
    SecTrustRef trust = challenge.protectionSpace.serverTrust;
    if (!known || !trust || SecTrustEvaluateWithError(trust, NULL)) { go(NSURLSessionAuthChallengePerformDefaultHandling, nil); return; }
    NSArray *chain = CFBridgingRelease(SecTrustCopyCertificateChain(trust));
    NSData *own = chain.count ? CFBridgingRelease(SecCertificateCopyData((__bridge SecCertificateRef)chain[0])) : nil;
    uint8_t hash[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(own.bytes, (CC_LONG)own.length, hash);
    if (own && [known isEqualToString:[[NSData dataWithBytes:hash length:sizeof hash] base64EncodedStringWithOptions:0]]) {
        go(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:trust]);
        return;
    }
    stranger = [own base64EncodedDataWithOptions:0];
    if (own) said = UNKNOWN_KEY;
    go(NSURLSessionAuthChallengeCancelAuthenticationChallenge, nil);
}
- (void)URLSession:(NSURLSession *)session dataTask:(NSURLSessionDataTask *)task didReceiveResponse:(NSURLResponse *)response completionHandler:(void (^)(NSURLSessionResponseDisposition))go {
    (void)session;
    said = [response isKindOfClass:NSHTTPURLResponse.class] ? ((NSHTTPURLResponse *)response).statusCode : 0;
    // What is said with a refusal is short, or it is a page for people.
    type = said ? [(NSHTTPURLResponse *)response valueForHTTPHeaderField:@"Content-Type"] : nil;
    BOOL refused = said >= 300 && [more containsObject:@"refusal"];
    if (refused) most = MOST_REFUSAL;
    head = said ? heads((NSHTTPURLResponse *)response, more) : nil;
    BOOL ok = (refused || (said >= 200 && said < 300))
              && ([response.URL.scheme isEqualToString:@"https"] || (stays && [task.originalRequest.URL.scheme isEqualToString:@"http"])) && response.expectedContentLength <= (long long)most;
    got = [NSMutableData data];
    // The file is for the answer, not for why there is none.
    if (said >= 300) into = -1;
    go(ok ? NSURLSessionResponseAllow : NSURLSessionResponseCancel);
}
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task willPerformHTTPRedirection:(NSHTTPURLResponse *)response newRequest:(NSURLRequest *)next completionHandler:(void (^)(NSURLRequest *))go {
    (void)session, (void)response;
    if (!stays) { go(next); return; }
    NSMutableURLRequest *same = [task.originalRequest mutableCopy];
    if (moves < 1 || !next.URL || !same_site(same.URL.absoluteString.UTF8String, next.URL.absoluteString.UTF8String)) { go(nil); return; }
    moves--;
    // All that was said is said again: macOS would leave some of it out.
    same.URL = next.URL;
    go(same);
}
- (void)URLSession:(NSURLSession *)session dataTask:(NSURLSessionDataTask *)task didReceiveData:(NSData *)data {
    (void)session;
    if (!got) return;
    if (into >= 0) {
        if (data.length <= most - wrote) {
            __block BOOL well = YES;
            [data enumerateByteRangesUsingBlock:^(const void *bytes, NSRange range, BOOL *stop) { if (!(well = new_write(self->into, bytes, range.length))) *stop = YES; }];
            wrote += data.length;
            if (well) return;
        }
    } else if (data.length <= most - got.length) { [got appendData:data]; return; }
    got = nil;
    [task cancel];
}
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task needNewBodyStream:(void (^)(NSInputStream *))go {
    (void)session;
    go([upload streamFor:task]);
}
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task didCompleteWithError:(NSError *)error {
    (void)session, (void)task;
    [upload end];
    NSData *all = stranger ?: error ? nil : [more containsObject:@"text"] ? in_utf8(got, type) : got;
    dispatch_async(dispatch_get_main_queue(), ^{
        self->done(all, self->said, self->head ?: @"");
        bloodcast_wake_loop();
    });
}
@end

static NSURLSessionTask *begin(NSURLRequest *ask, NSUInteger most, BOOL stays, BloodcastUpload *upload, NSString *more, void (^done)(NSData *, NSInteger, NSString *)) {
    BloodcastFetch *f = [BloodcastFetch new];
    f->more = [more componentsSeparatedByString:@"\n"];
    f->known = pinned(f->more);
    f->into = written_to(f->more);
    BOOL slow = upload || most > (NSUInteger)4 << 20;
    // The second is for what takes longer. A device that one extension may talk to is no other one's, so its connection is not kept.
    static NSURLSession *sessions[2];
    NSURLSession *session = f->known ? nil : sessions[slow];
    if (!session) {
        NSURLSessionConfiguration *how = NSURLSessionConfiguration.ephemeralSessionConfiguration;
        how.timeoutIntervalForRequest = slow ? 60 : 15;
        how.timeoutIntervalForResource = slow ? 600 : 30;
        how.HTTPShouldSetCookies = NO;
        how.URLCache = nil;
        how.HTTPAdditionalHeaders = @{@"User-Agent": @"Bloodcast"};
        session = [NSURLSession sessionWithConfiguration:how];
        if (!f->known) sessions[slow] = session;
    }
    f->most = most;
    f->stays = stays;
    // Nothing is sent twice, and who asks for the new address hears it.
    BOOL reads = [ask.HTTPMethod isEqualToString:@"GET"] || [ask.HTTPMethod isEqualToString:@"HEAD"], asks = NO;
    for (NSString *line in f->more) asks |= [line caseInsensitiveCompare:@"header location"] == NSOrderedSame;
    f->moves = stays && reads && !upload && !asks ? MOST_MOVES : 0;
    f->upload = upload;
    f->done = done;
    NSURLSessionDataTask *task = upload ? [session uploadTaskWithStreamedRequest:ask] : [session dataTaskWithRequest:ask];
    task.delegate = f;
    [task resume];
    if (f->known) [session finishTasksAndInvalidate];
    return task;
}

// Gets `url` and gives its body to `done` on the main thread, or nil when that failed or it was longer than
// `most`. Nothing is kept: no cookies, no cache, no login.
void bloodcast_fetch(NSString *url, NSString *accept, NSUInteger most, void (^done)(NSData *)) {
    NSMutableURLRequest *ask = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:url]];
    [ask setValue:accept forHTTPHeaderField:@"Accept"];
    begin(ask, most, NO, nil, nil, ^(NSData *data, NSInteger said, NSString *head) { (void)said, (void)head, done(data); });
}

// The same for an extension: from nowhere else than where `ask` goes. `done` also learns what the server said. Blood lets it ask
// without `https` only on this Mac and in the same network.
void bloodcast_fetch_for(NSURLRequest *ask, NSUInteger most, void (^done)(NSData *, NSInteger)) {
    begin(ask, most, YES, nil, nil, ^(NSData *data, NSInteger said, NSString *head) { (void)head, done(data, said); });
}

void bloodcast_ask_for(NSMutableURLRequest *ask, BloodcastUpload *upload, NSUInteger most, NSString *more, void (^done)(NSData *, NSInteger, NSString *)) {
    if (!upload) { begin(ask, most, YES, nil, more, done); return; }
    // Without a length it would go in chunks, which many servers don't take.
    [ask setValue:@(upload.length).stringValue forHTTPHeaderField:@"Content-Length"];
    // Only we know what stands between the parts of a form.
    if ([upload.type hasPrefix:@"multipart/"] || ![ask valueForHTTPHeaderField:@"Content-Type"]) [ask setValue:upload.type forHTTPHeaderField:@"Content-Type"];
    begin(ask, most, YES, upload, more, done);
}

#include "../market.h"

static void market_wake(void) { dispatch_async(dispatch_get_main_queue(), ^{ bloodcast_wake_loop(); }); }

static char *market_cache_dir(void) {
    @autoreleasepool {
        NSURL *base = [NSFileManager.defaultManager URLsForDirectory:NSCachesDirectory inDomains:NSUserDomainMask].firstObject;
        return base ? strdup([base URLByAppendingPathComponent:@"Bloodcast"].fileSystemRepresentation) : NULL;
    }
}

static NSURLSessionTask *market_task;
static size_t market_came(void) { return (size_t)MAX(market_task.countOfBytesReceived, 0); }

static void market_download(const char *url, size_t limit, MarketJob *job) {
    NSString *from = [NSString stringWithUTF8String:url];
    if (![NSURL URLWithString:from]) { market_received(job, NULL, 0); return; }
    NSURLRequest *ask = [NSURLRequest requestWithURL:[NSURL URLWithString:from]];
    market_task = begin(ask, limit, YES, nil, nil, ^(NSData *data, NSInteger status, NSString *head) {
        (void)head;
        market_received(job, data.bytes, status == 200 ? data.length : 0);
    });
}

void bloodcast_fetch_picture(NSString *url, void (^done)(NSData *)) {
    NSURL *site = [NSURL URLWithString:url];
    if (!site) { done(nil); return; }
    NSMutableURLRequest *ask = [NSMutableURLRequest requestWithURL:site];
    [ask setValue:@"image/*, */*;q=0.5" forHTTPHeaderField:@"Accept"];
    bloodcast_fetch_for(ask, 4 << 20, ^(NSData *data, NSInteger said) { (void)said, done(data); });
}
