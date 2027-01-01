// What a browser brings back when somebody signs in.
#import "shared.h"
#include "../signin.h"

static void signin_wake(void) { dispatch_async(dispatch_get_main_queue(), ^{ bloodcast_wake_loop(); }); }
