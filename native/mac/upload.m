// Sends files for an extension without having them in memory.
#import "shared.h"
#include <stdatomic.h>
#include "../sent.h"
#import "upload.h"

@implementation BloodcastUpload {
    Sent *_sent;
    dispatch_queue_t _line;
    // Which of the streams is the one that is read. An older one ends.
    _Atomic unsigned _turn;
}
- (instancetype)initWithParts:(NSArray<NSString *> *)parts own:(NSString *)own {
    if (!(self = [super init])) return nil;
    char *said[parts.count + 1];
    for (NSUInteger i = 0; i < parts.count; i++) said[i] = (char *)parts[i].UTF8String;
    _sent = sent_open(said, parts.count, own.fileSystemRepresentation);
    _line = dispatch_queue_create("upload", DISPATCH_QUEUE_SERIAL);
    return _sent ? self : nil;
}
- (void)dealloc { sent_close(_sent); }
- (NSString *)type { return @(_sent->type); }
- (int64_t)length { return _sent->len; }
- (void)end { _turn++; }

- (NSInputStream *)streamFor:(NSURLSessionTask *)task {
    NSInputStream *in;
    NSOutputStream *out;
    [NSStream getBoundStreamsWithBufferSize:1 << 18 inputStream:&in outputStream:&out];
    unsigned turn = ++_turn;
    dispatch_async(_line, ^{
        sent_rewind(self->_sent);
        [out open];
        uint8_t *some = malloc(1 << 16);
        if (!some) abort();
        ssize_t n;
        while ((n = sent_read(self->_sent, some, 1 << 16)) > 0) {
            for (ssize_t at = 0; at < n;) {
                // Writing would wait for good when nobody reads any more.
                while (self->_turn == turn && !out.hasSpaceAvailable && out.streamStatus < NSStreamStatusAtEnd) usleep(1000);
                NSInteger went = self->_turn == turn && out.hasSpaceAvailable ? [out write:some + at maxLength:(NSUInteger)(n - at)] : -1;
                if (went <= 0) { at = n + 1; n = -2; break; }
                at += went;
            }
            if (n < 0) break;
        }
        free(some);
        // A file that lost its end can't be sent as it was announced.
        if (n == -1) [task cancel];
        [out close];
    });
    return in;
}
@end
