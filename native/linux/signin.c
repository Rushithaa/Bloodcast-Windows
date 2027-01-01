// What a browser brings back when somebody signs in.
#include "host.h"
#include "../signin.h"

static void signin_wake(void) { bloodcast_wake_loop(); }
