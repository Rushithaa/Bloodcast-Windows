// Questions to other apps through Accessibility, for the files that ask them. None is asked on the main thread. After the first one
// without an answer there are no more: each would take as long again, and a change would come whenever the app wakes up.
#include <math.h>
#include <stdatomic.h>

// The questions of one command. `newest` counts the commands, and an older one stops as soon as there is a newer one. Without
// it nothing else ends them.
typedef struct {
    _Atomic uint64_t *newest;
    uint64_t number;
    // How long one answer may take, in seconds, and when all of them have to be there.
    float patience;
    CFAbsoluteTime until;
    bool silent;
} Errand;

static bool is_off(const Errand *e) { return e->newest && atomic_load(e->newest) != e->number; }

// Asks `element` something, for at most `most` seconds. An element has a patience of its own, which is 6 seconds until it is
// set, also when it came from one that has less.
static AXError ask(Errand *e, AXUIElementRef element, float most, AXError (^question)(void)) {
    CFAbsoluteTime start = CFAbsoluteTimeGetCurrent();
    if (start >= e->until) e->silent = true;
    if (!element || CFGetTypeID(element) != AXUIElementGetTypeID() || e->silent || is_off(e)) return kAXErrorCannotComplete;
    float wait = (float)fmax(0.02, fmin(most, e->until - start));
    AXUIElementSetMessagingTimeout(element, wait);
    AXError said = question();
    // An app can also say at once that it can't.
    if (said == kAXErrorCannotComplete && CFAbsoluteTimeGetCurrent() - start > wait * 0.9) e->silent = true;
    return said;
}

static id ax_value(Errand *e, AXUIElementRef element, CFStringRef name) {
    __block CFTypeRef value = NULL;
    AXError said = ask(e, element, e->patience, ^{ return AXUIElementCopyAttributeValue(element, name, &value); });
    id got = CFBridgingRelease(value);
    return said == kAXErrorSuccess ? got : nil;
}

static id ax_app(pid_t pid) { return CFBridgingRelease(AXUIElementCreateApplication(pid)); }
