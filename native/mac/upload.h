// Something to send that is read from files while it goes (sent.h).
@interface BloodcastUpload : NSObject
// Four parts for each piece, see `sent_open`. Returns nil when one of the files can't be sent.
- (instancetype)initWithParts:(NSArray<NSString *> *)parts own:(NSString *)own;
- (NSString *)type;
- (int64_t)length;
- (NSInputStream *)streamFor:(NSURLSessionTask *)task;
- (void)end;
@end
// The number in place of what a site says when nobody vouches for its certificate, and it is not the one that was named. Its bytes are
// what `done` gets then. No status is that high.
#define UNKNOWN_KEY 9495
// `bloodcast_fetch_for` with more to it: `upload` for a body, or nil, and lines that say what else is wanted. `refusal`: what a site
// says when it refuses, if that is short. `header NAME`: this header of the answer, which `done` gets as lines of a name and a value.
// `text`: what comes in other letters than UTF-8 is turned into that. `most N`: so many bytes may come to be kept in a file.
// `into N`: what comes is written to that open file while it comes, and `done` gets nothing of it. `pin KEY`: a certificate that nobody vouches for is fine if this is its SHA-256 in Base64. `pin` alone: it only wants to know it.
void bloodcast_ask_for(NSMutableURLRequest *ask, BloodcastUpload *upload, NSUInteger most, NSString *more, void (^done)(NSData *, NSInteger, NSString *));
