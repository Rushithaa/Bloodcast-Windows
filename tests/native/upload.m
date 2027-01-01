// Checks what an extension can send: files where it may, whole and with their length, and none by a link, a pipe, a second name or
// a way around. A small server on 127.0.0.1 hears it, in this program.
#import "../../native/mac/shared.h"
#import "../../native/mac/upload.h"
#include <CommonCrypto/CommonDigest.h>
#include <mach/mach.h>
#include <netinet/in.h>
#include <objc/runtime.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include "stand_ins.inc"
#include "../../native/kept_picture.inc"

uint64_t bloodcast_trash(const uint8_t *path, size_t n) { (void)path, (void)n; return 0; }
uint64_t bloodcast_market_index(const uint8_t *bytes, size_t size, uint64_t arm) { (void)bytes, (void)size, (void)arm; return 0; }
uint64_t bloodcast_market_names(const uint8_t *bytes, size_t size, uint64_t arm) { return bloodcast_market_index(bytes, size, arm); }
uint64_t bloodcast_spawn_told(const char *program, char *const *argv, NSData *told, const char *folder) { (void)program, (void)argv, (void)told, (void)folder; return 0; }

uint64_t bloodcast_run_stop(uint64_t run, uint64_t now) { (void)run, (void)now; return 0; }

uint64_t bloodcast_talk_open(void), bloodcast_talk_ready(uint64_t talk), bloodcast_talk_failed(uint64_t talk, uint64_t at);
uint64_t bloodcast_talk_read(uint64_t talk, uint64_t at, uint8_t *out, size_t cap);
uint64_t bloodcast_talk_head(uint64_t talk, uint64_t at, uint8_t *out, size_t cap);
void bloodcast_talk_fetch(uint64_t talk, const uint8_t *bytes, size_t len);
void bloodcast_talk_close(uint64_t talk), bloodcast_talk_send(uint64_t talk, const uint8_t *bytes, size_t len);

static int g_bad;
static void check(const char *what, bool ok) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) g_bad++;
}

// --- The server: it notes the head and the body of the last request, and how many there were.

static char g_head[8192], g_body[65536];
static _Atomic long g_length, g_asked;
static unsigned g_port;
static const char *g_shrink;

static void *serve(void *arg) {
    int door = (int)(intptr_t)arg;
    for (int fd; (fd = accept(door, NULL, NULL)) >= 0; close(fd)) {
        int on = 1;
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
        static char some[1 << 16];
        size_t got = 0;
        char *end = NULL;
        for (ssize_t n; !end && got < sizeof g_head - 1 && (n = recv(fd, g_head + got, sizeof g_head - 1 - got, 0)) > 0;) {
            got += (size_t)n, g_head[got] = 0;
            end = strstr(g_head, "\r\n\r\n");
        }
        if (!end) continue;
        long body = (long)(g_head + got - end - 4), wants = strcasestr(g_head, "\r\nContent-Length:") ? atol(strcasestr(g_head, "\r\nContent-Length:") + 17) : -1;
        memset(g_body, 0, sizeof g_body);
        memcpy(g_body, end + 4, (size_t)body);
        end[2] = 0;
        if (g_shrink) truncate(g_shrink, 10);
        for (ssize_t n; body < wants && (n = recv(fd, some, sizeof some, 0)) > 0; body += n)
            if (body < (long)sizeof g_body - 1) memcpy(g_body + body, some, MIN((size_t)n, sizeof g_body - 1 - (size_t)body));
        g_length = body;
        g_asked++;
        char said[400];
        if (strstr(g_head, " /moved ")) snprintf(said, sizeof said, "HTTP/1.1 307 Moved\r\nLocation: http://127.0.0.1:%u/else\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", g_port);
        else if (strstr(g_head, " /why ") || strstr(g_head, " /wordy ")) {
            int long_one = strstr(g_head, " /wordy ") != NULL;
            snprintf(said, sizeof said, "HTTP/1.1 422 No\r\nX-Reset: 17\r\nSet-Cookie: a=1; Path=/\r\nSet-Cookie: b=2\r\nX-Other: private\r\nContent-Length: %d\r\nConnection: close\r\n\r\n%s", long_one ? 65537 : 9, long_one ? "" : "too\nlong\n");
            if (long_one) send(fd, said, strlen(said), 0), memset(some, 'x', sizeof some), send(fd, some, sizeof some, 0), strcpy(said, "x");
        }
        else snprintf(said, sizeof said, "HTTP/1.1 %s\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok", strstr(g_head, " /no ") ? "401 No" : "200 OK");
        send(fd, said, strlen(said), 0);
        shutdown(fd, SHUT_WR);
        while (recv(fd, some, sizeof some, 0) > 0) {}
    }
    return NULL;
}

// The home, Bloodcast's folder in it, and that of the extension.
static NSString *g_home, *g_own, *g_folder;
// What it hears of what is said at `path` when it wants `more`: the number, the headers and the text.
static NSString *hears(NSString *path, NSString *more) {
    uint64_t talk = bloodcast_talk_open();
    NSData *d = [[NSString stringWithFormat:@"%@|GET|||||%@|", [path hasPrefix:@"https"] ? path : [NSString stringWithFormat:@"http://127.0.0.1:%u%@", g_port, path], more] dataUsingEncoding:NSUTF8StringEncoding];
    NSMutableData *parts = [d mutableCopy];
    for (NSUInteger i = 0; i < parts.length; i++) if (((char *)parts.mutableBytes)[i] == '|') ((char *)parts.mutableBytes)[i] = 0;
    bloodcast_talk_fetch(talk, parts.bytes, parts.length);
    NSDate *late = [NSDate dateWithTimeIntervalSinceNow:15];
    while (!bloodcast_talk_ready(talk) && late.timeIntervalSinceNow > 0) [NSRunLoop.mainRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.005]];
    static uint8_t head[1000], body[1 << 17];
    NSString *(^text)(uint8_t *, uint64_t) = ^(uint8_t *bytes, uint64_t n) { return [[NSString alloc] initWithBytes:bytes length:n encoding:NSUTF8StringEncoding]; };
    NSString *all = [NSString stringWithFormat:@"%llu|%@|%@", bloodcast_talk_failed(talk, 0), text(head, bloodcast_talk_head(talk, 0, head, sizeof head)), text(body, bloodcast_talk_read(talk, 0, body, sizeof body))];
    bloodcast_talk_close(talk);
    return all;
}
static void what_is_said(void) {
    check("what a site says when it refuses is there for who wants it", [hears(@"/why", @"refusal") isEqual:@"422||too\nlong\n"] && [hears(@"/why", @"") isEqual:@"422||"]);
    check("and so are the headers that were named, and no others", [hears(@"/why", @"header x-reset\nheader gone") isEqual:@"422|x-reset 17\n|"] && [hears(@"/a", @"refusal\nheader content-length") isEqual:@"0|content-length 2\n|ok"]);
    NSString *both = hears(@"/why", @"header set-cookie");
    check("one that comes twice is there twice", [both containsString:@"a=1"] && [both containsString:@"b=2"]);
    check("a refusal of more than 64 KB is only a number, with its headers", [hears(@"/wordy", @"refusal\nheader x-reset") isEqual:@"422|x-reset 17\n|"]);
}

// A lamp at home: it speaks TLS, and nobody but itself vouches for it. Only this Mac can reach it, and it notes what it was asked.
static const char g_lamp[] =
    "import http.server, ssl, sys\n"
    "place = sys.argv[1]\n"
    "class Lamp(http.server.BaseHTTPRequestHandler):\n"
    "    def do_GET(self):\n"
    "        open(place + '.asked', 'a').write(self.path + '\\n')\n"
    "        self.send_response(200), self.send_header('Content-Type', 'text/plain'), self.send_header('Content-Length', '2'), self.end_headers()\n"
    "        self.wfile.write(b'on')\n"
    "    def log_message(self, *what): pass\n"
    "server = http.server.HTTPServer(('127.0.0.1', int(sys.argv[2])), Lamp)\n"
    "how = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)\n"
    "how.load_cert_chain(place + '.pem', place + '.key')\n"
    "server.socket = how.wrap_socket(server.socket, server_side=True)\n"
    "open(place + '.port', 'w').write(str(server.server_port))\n"
    "server.serve_forever()\n";

static NSTask *does(NSString *program, NSArray *with) {
    NSTask *task = [NSTask new];
    task.launchPath = program, task.arguments = with;
    task.standardOutput = task.standardError = NSFileHandle.fileHandleWithNullDevice;
    [task launch];
    return task;
}
static NSString *reads(NSString *path) { return [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil] ?: @""; }
// Lights it at `port`, or at any with "0".
static NSTask *lamp(NSString *place, NSString *port) {
    NSString *(^at)(NSString *) = ^(NSString *end) { return [place stringByAppendingString:end]; };
    [does(@"/usr/bin/openssl", @[@"req", @"-x509", @"-newkey", @"rsa:2048", @"-nodes", @"-keyout", at(@".key"), @"-out", at(@".pem"), @"-days", @"30", @"-subj", @"/CN=lamp"]) waitUntilExit];
    [does(@"/usr/bin/openssl", @[@"x509", @"-in", at(@".pem"), @"-outform", @"der", @"-out", at(@".der")]) waitUntilExit];
    NSTask *task = does(@"/usr/bin/python3", @[@"-B", @"-c", @(g_lamp), place, port]);
    for (int i = 0; i < 500 && !reads(at(@".port")).length; i++) usleep(20000);
    return task;
}
static NSString *key_of(NSString *place) {
    NSData *der = [NSData dataWithContentsOfFile:[place stringByAppendingString:@".der"]];
    uint8_t hash[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(der.bytes, (CC_LONG)der.length, hash);
    return [[NSData dataWithBytes:hash length:sizeof hash] base64EncodedStringWithOptions:0];
}
static void what_vouches_for_itself(void) {
    NSString *one = [g_own stringByAppendingPathComponent:@"one"], *two = [g_own stringByAppendingPathComponent:@"two"];
    NSTask *task = lamp(one, @"0");
    NSString *port = reads([one stringByAppendingString:@".port"]), *url = [NSString stringWithFormat:@"https://127.0.0.1:%@/", port], *key = key_of(one);
    NSString *own = [[NSData dataWithContentsOfFile:[one stringByAppendingString:@".der"]] base64EncodedStringWithOptions:0];
    check("a device that vouches for itself is refused", port.length && [hears(url, @"refusal") isEqual:@"1||"]);
    check("for who may allow it, its certificate is told", own.length && [hears(url, @"refusal\npin") isEqual:[@"9495||" stringByAppendingString:own]]);
    check("and it hears nothing of what it was to be asked", !reads([one stringByAppendingString:@".asked"]).length);
    check("once its key is known it answers", [hears(url, [NSString stringWithFormat:@"pin %@\nheader content-type", key]) isEqual:@"0|content-type text/plain\n|on"]);
    check("to nobody else", [hears(url, @"") isEqual:@"1||"] && [hears(url, @"pin") hasPrefix:@"9495|"] && [reads([one stringByAppendingString:@".asked"]) isEqual:@"/\n"]);
    [task terminate], [task waitUntilExit];
    task = lamp(two, port);
    check("another one in its place is refused, and hears nothing", reads([two stringByAppendingString:@".port"]).length && [hears(url, [@"pin " stringByAppendingString:key]) hasPrefix:@"9495||"] && !reads([two stringByAppendingString:@".asked"]).length);
    [task terminate], [task waitUntilExit];
}

// Sends `pieces` to `path`: 0 when it went, or why it did not.
static uint64_t sends(NSString *path, NSString *method, NSString *head, NSArray<NSString *> *pieces) {
    uint64_t talk = bloodcast_talk_open();
    NSMutableData *d = [NSMutableData data];
    NSString *url = [NSString stringWithFormat:@"http://127.0.0.1:%u%@", g_port, path];
    for (NSString *one in [@[url, method, head, @"", @"", @"", g_folder, @""] arrayByAddingObjectsFromArray:pieces]) {
        [d appendData:[one dataUsingEncoding:NSUTF8StringEncoding]];
        [d appendBytes:"" length:1];
    }
    bloodcast_talk_send(talk, d.bytes, d.length);
    NSDate *late = [NSDate dateWithTimeIntervalSinceNow:15];
    while (!bloodcast_talk_ready(talk) && late.timeIntervalSinceNow > 0) [NSRunLoop.mainRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.005]];
    uint64_t how = bloodcast_talk_ready(talk) ? bloodcast_talk_failed(talk, 0) : 9999;
    bloodcast_talk_close(talk);
    return how;
}
static uint64_t sends_file(NSString *root, NSString *path) { return sends(@"/a", @"PUT", @"", @[@"", @"", root, path]); }
static bool head_has(const char *line) { return strcasestr(g_head, line) != NULL; }
static uint64_t footprint(void) {
    task_vm_info_data_t info;
    mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
    return task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &n) ? 0 : info.phys_footprint;
}
static void large(NSString *path, off_t size) {
    int fd = open(path.fileSystemRepresentation, O_CREAT | O_WRONLY, 0600);
    ftruncate(fd, size), close(fd);
}

static void what_goes(NSString *in) {
    check("a file goes as the whole body", sends_file(in, @"sub/leaf.png") == 0 && g_length == 9 && !strcmp(g_body, "leaf\0data") && !memcmp(g_body, "leaf\0data", 9));
    check("with its length, its kind and the method", head_has("PUT /a HTTP/1.1\r\n") && head_has("Content-Length: 9\r\n") && head_has("Content-Type: image/png\r\n") && !head_has("chunked"));
    check("or with the kind that was named", !sends(@"/a", @"POST", @"Content-Type: x/y\nX-Key: k", @[@"", @"", in, @"sub/leaf.png"]) && head_has("Content-Type: x/y\r\n") && head_has("X-Key: k\r\n"));
    check("an empty file goes too", sends_file(in, @"empty") == 0 && g_length == 0 && head_has("Content-Length: 0\r\n"));

    check("a form goes with texts and files", !sends(@"/a", @"POST", @"Content-Type: x/y", @[@"title", @"A \"leaf\"\r\n--x", @"", @"", @"file\"\r\nX: y", @"", in, @"sub/o\"k.txt"]));
    char *edge = strcasestr(g_head, "Content-Type: multipart/form-data; boundary=");
    NSString *line = edge ? [[NSString alloc] initWithBytes:edge + 44 length:strcspn(edge + 44, "\r\n") encoding:NSUTF8StringEncoding] : @"none";
    NSString *whole = [NSString stringWithFormat:@"--%@\r\nContent-Disposition: form-data; name=\"title\"\r\n\r\nA \"leaf\"\r\n--x\r\n--%@\r\nContent-Disposition: form-data; name=\"file%%22%%0D%%0AX: y\"; filename=\"o%%22k.txt\"\r\nContent-Type: text/plain\r\n\r\nhello\r\n--%@--\r\n", line, line, line];
    check("as a browser would write it", !strcmp(g_body, whole.UTF8String) && (size_t)g_length == strlen(g_body));
    check("whatever stands in it, its edge is not to be guessed", line.length == 32);

    check("what it made itself goes, and a file in the home folder that was chosen", !sends_file(g_folder, @"kept/shot") && !strcmp(g_body, "shot") && !sends_file(g_home, @"plan.txt"));

    check("why a site does not want it is told", sends(@"/no", @"POST", @"", @[@"", @"", in, @"sub/leaf.png"]) == 401);
    long asked = g_asked;
    check("and it goes nowhere else", sends(@"/moved", @"POST", @"", @[@"", @"", in, @"sub/leaf.png"]) == 307 && g_asked == asked + 1);
}

static void what_stays(NSString *in) {
    long asked = g_asked;
    NSString *(^at)(NSString *) = ^(NSString *name) { return [in stringByAppendingPathComponent:name]; };
    symlink([g_own stringByAppendingPathComponent:@"secrets/x.txt"].fileSystemRepresentation, at(@"link").fileSystemRepresentation);
    symlink(at(@"sub/leaf.png").fileSystemRepresentation, at(@"near").fileSystemRepresentation);
    symlink([g_home stringByAppendingPathComponent:@"private"].fileSystemRepresentation, at(@"away").fileSystemRepresentation);
    link([g_own stringByAppendingPathComponent:@"secrets/x.txt"].fileSystemRepresentation, at(@"twin").fileSystemRepresentation);
    mkfifo(at(@"pipe").fileSystemRepresentation, 0600);
    check("a link is not followed", sends_file(in, @"link") == 1 && sends_file(in, @"near") == 1);
    check("nor one on the way", sends_file(in, @"away/diary.txt") == 1);
    check("nobody gets out of a folder", sends_file(in, @"../private/diary.txt") == 1 && sends_file(in, @"sub/../../private/diary.txt") == 1 && sends_file(in, [g_home stringByAppendingPathComponent:@"private/diary.txt"]) == 1 && sends_file(in, @"./sub/leaf.png") == 1 && sends_file(in, @"sub//leaf.png") == 1);
    check("a secret stays, by any name and way", sends_file(g_own, @"secrets/x.txt") == 1 && sends_file(g_own, @"SECRETS/X.TXT") == 1 && sends_file([g_own stringByAppendingPathComponent:@"secrets"], @"x.txt") == 1 && sends_file(in, @"twin") == 1);
    NSString *others = [g_own stringByAppendingPathComponent:@"extensions/other"];
    check("nor does anything else of Bloodcast go", sends_file(g_own, @"clips.tsv") == 1 && sends_file(others, @"kept/shot") == 1 && sends_file([others stringByAppendingPathComponent:@"kept"], @"shot") == 1 && sends_file(g_folder, @"about.txt") == 1);
    symlink(g_own.fileSystemRepresentation, at(@"inside").fileSystemRepresentation);
    check("not even by a folder that leads there", sends_file(at(@"inside"), @"clips.tsv") == 1 && sends_file(at(@"inside"), @"extensions/other/kept/shot") == 1);
    symlink(g_home.fileSystemRepresentation, at(@"all").fileSystemRepresentation);
    check("and the whole home folder is no folder that can be needed", sends_file(g_home, @"private/diary.txt") == 1 && sends_file(at(@"all"), @"private/diary.txt") == 1);
    check("a pipe keeps nobody waiting, and a folder is no file", sends_file(in, @"pipe") == 1 && sends_file(in, @"sub") == 1 && sends_file(@"/dev", @"null") == 1);
    check("nothing is no file either", sends_file(in, @"gone") == 1 && sends_file(in, @"") == 1 && sends_file(@"relative", @"x") == 1 && sends(@"/a", @"POST", @"", @[]) == 1);
    check("a body can't have a second part", sends(@"/a", @"POST", @"", @[@"", @"", in, @"sub/leaf.png", @"b", @"c", @"", @""]) == 1 && sends(@"/a", @"POST", @"", @[@"b", @"c", @"", @"", @"", @"", in, @"sub/leaf.png"]) == 1);
    large(at(@"over"), (100 << 20) + 1);
    large(at(@"half"), 60 << 20);
    check("more than 100 MB stay, also in two files", sends_file(in, @"over") == 1 && sends(@"/a", @"POST", @"", @[@"a", @"", in, @"half", @"b", @"", in, @"half"]) == 1);
    check("the site heard of none of it", g_asked == asked);
}

static void what_is_large(NSString *in) {
    NSString *path = [in stringByAppendingPathComponent:@"large"];
    large(path, 100 << 20);
    __block uint64_t most = 0;
    uint64_t before = footprint();
    dispatch_source_t watch = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_global_queue(0, 0));
    dispatch_source_set_timer(watch, 0, 5 * NSEC_PER_MSEC, 0);
    dispatch_source_set_event_handler(watch, ^{ most = MAX(most, footprint()); });
    dispatch_resume(watch);
    bool went = sends_file(in, @"large") == 0 && g_length == 100 << 20;
    dispatch_source_cancel(watch);
    check("100 MB go", went);
    long mb = (long)((MAX(most, before) - before) >> 20);
    if (mb >= 25) printf("it took %ld MB\n", mb);
    check("and are never in memory", mb < 25);

    g_shrink = path.fileSystemRepresentation;
    NSDate *start = NSDate.date;
    check("a file that gets shorter on the way ends it at once", sends_file(in, @"large") == 1 && -start.timeIntervalSinceNow < 10);
    g_shrink = NULL;
    check("and the next one goes again", sends_file(in, @"sub/leaf.png") == 0);
}

int main(void) {
    @autoreleasepool {
        setvbuf(stdout, NULL, _IOLBF, 0);
        signal(SIGPIPE, SIG_IGN);
        int door = socket(AF_INET, SOCK_STREAM, 0);
        struct sockaddr_in here = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
        socklen_t size = sizeof here;
        bind(door, (struct sockaddr *)&here, size), listen(door, 8), getsockname(door, (struct sockaddr *)&here, &size);
        g_port = ntohs(here.sin_port);
        pthread_t server;
        pthread_create(&server, NULL, serve, (void *)(intptr_t)door);

        char place[PATH_MAX];
        g_home = [@(realpath(NSTemporaryDirectory().fileSystemRepresentation, place)) stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
        g_own = [g_home stringByAppendingPathComponent:@".bloodcast"];
        g_folder = [g_own stringByAppendingPathComponent:@"extensions/drops"];
        setenv("HOME", g_home.fileSystemRepresentation, 1);
        NSFileManager *files = NSFileManager.defaultManager;
        NSString *in = [g_home stringByAppendingPathComponent:@"open"];
        for (NSString *one in @[@"open/sub", @"private", @".bloodcast/secrets", @".bloodcast/extensions/drops/kept", @".bloodcast/extensions/other/kept"]) [files createDirectoryAtPath:[g_home stringByAppendingPathComponent:one] withIntermediateDirectories:YES attributes:nil error:nil];
        NSDictionary *all = @{@"open/sub/leaf.png": [NSData dataWithBytes:"leaf\0data" length:9], @"open/sub/o\"k.txt": [NSData dataWithBytes:"hello" length:5], @"open/empty": NSData.data,
                              @"private/diary.txt": [NSData dataWithBytes:"mine" length:4], @"plan.txt": [NSData dataWithBytes:"plan" length:4], @".bloodcast/secrets/x.txt": [NSData dataWithBytes:"token" length:5], @".bloodcast/clips.tsv": [NSData dataWithBytes:"copied" length:6],
                              @".bloodcast/extensions/drops/kept/shot": [NSData dataWithBytes:"shot" length:4], @".bloodcast/extensions/other/kept/shot": [NSData dataWithBytes:"theirs" length:6]};
        for (NSString *name in all) [all[name] writeToFile:[g_home stringByAppendingPathComponent:name] atomically:NO];
        what_goes(in);
        what_is_said();
        what_vouches_for_itself();
        what_stays(in);
        what_is_large(in);
        [files removeItemAtPath:g_home error:nil];
        return g_bad != 0;
    }
}
