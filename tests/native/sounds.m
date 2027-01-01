// Checks which sound devices are offered, and what choosing one sets. The devices are made up, and then those of this Mac are listed.
// Nothing is ever set on this Mac.
#import "../../native/mac/shared.h"
#import <CoreAudio/CoreAudio.h>
#include <dlfcn.h>
#include <objc/runtime.h>
#include <stdatomic.h>
#include "stand_ins.inc"

void bloodcast_sounds_ask(uint64_t what, const uint8_t *id, size_t len);
uint64_t bloodcast_sounds_told(uint8_t *out, size_t cap);
int64_t bloodcast_target(void) { return 0; }

typedef struct { bool out, in, plain, hidden, alerts, gone; const char *uid, *name; } Made;
static Made g_made[] = {
    {.out = true, .plain = true, .alerts = true, .uid = "speakers", .name = "Speakers"},
    {.out = true, .in = true, .plain = true, .alerts = true, .uid = "pods", .name = "Ada\xE2\x80\x99s\tAir\nPods"},
    {.out = true, .plain = true, .hidden = true, .uid = "hidden", .name = "Hidden"},
    {.out = true, .uid = "odd", .name = "Never the default"},
    {.out = true, .plain = true, .uid = "joined", .name = "Multi-Output Device"},
};
enum { COUNT = sizeof g_made / sizeof *g_made, FIRST = 11 };
static bool g_real;
static _Atomic bool g_hangs;
static _Atomic int g_sets;
static AudioObjectID g_out = 11, g_in = 12, g_alerts = 11;

OSStatus AudioObjectSetPropertyData(AudioObjectID o, const AudioObjectPropertyAddress *a, UInt32 n, const void *q, UInt32 size, const void *in) {
    (void)o, (void)n, (void)q, (void)size;
    g_sets++;
    if (g_real) return kAudioHardwareIllegalOperationError;
    AudioObjectID to = *(const AudioObjectID *)in;
    if (a->mSelector == kAudioHardwarePropertyDefaultOutputDevice) g_out = to;
    else if (a->mSelector == kAudioHardwarePropertyDefaultInputDevice) g_in = to;
    else if (a->mSelector == kAudioHardwarePropertyDefaultSystemOutputDevice) g_alerts = to;
    return noErr;
}
OSStatus AudioObjectGetPropertyDataSize(AudioObjectID o, const AudioObjectPropertyAddress *a, UInt32 n, const void *q, UInt32 *size) {
    if (g_real) return ((typeof(&AudioObjectGetPropertyDataSize))dlsym(RTLD_NEXT, "AudioObjectGetPropertyDataSize"))(o, a, n, q, size);
    while (g_hangs) usleep(1000);
    if (o == kAudioObjectSystemObject) { *size = 0; for (int i = 0; i < COUNT; i++) *size += g_made[i].gone ? 0 : 4; }
    else *size = (a->mScope == kAudioObjectPropertyScopeInput ? g_made[o - FIRST].in : g_made[o - FIRST].out) ? 4 : 0;
    return noErr;
}
OSStatus AudioObjectGetPropertyData(AudioObjectID o, const AudioObjectPropertyAddress *a, UInt32 n, const void *q, UInt32 *size, void *out) {
    if (g_real) return ((typeof(&AudioObjectGetPropertyData))dlsym(RTLD_NEXT, "AudioObjectGetPropertyData"))(o, a, n, q, size, out);
    UInt32 *is = out;
    switch (a->mSelector) {
        case kAudioHardwarePropertyDevices: for (UInt32 i = 0; i < COUNT; i++) if (!g_made[i].gone) *is++ = i + FIRST; return noErr;
        case kAudioHardwarePropertyDefaultOutputDevice: *is = g_out; return noErr;
        case kAudioHardwarePropertyDefaultInputDevice: *is = g_in; return noErr;
        case kAudioHardwarePropertyDefaultSystemOutputDevice: *is = g_alerts; return noErr;
        case kAudioDevicePropertyDeviceCanBeDefaultDevice: *is = g_made[o - FIRST].plain; return noErr;
        case kAudioDevicePropertyDeviceCanBeDefaultSystemDevice: *is = g_made[o - FIRST].alerts; return noErr;
        case kAudioDevicePropertyIsHidden: *is = g_made[o - FIRST].hidden; return noErr;
        case kAudioDevicePropertyDeviceUID: *(CFStringRef *)out = CFStringCreateWithCString(NULL, g_made[o - FIRST].uid, kCFStringEncodingUTF8); return noErr;
        case kAudioObjectPropertyName: *(CFStringRef *)out = CFStringCreateWithCString(NULL, g_made[o - FIRST].name, kCFStringEncodingUTF8); return noErr;
    }
    return kAudioHardwareUnknownPropertyError;
}

#define CHECK(ok, what) do { if (!(ok)) { printf("sounds: %s (line %d)\n", what, __LINE__); return 1; } } while (0)

static NSString *told(void) {
    static uint8_t out[65536];
    for (int i = 0; i < 2500; i++) {
        uint64_t n = bloodcast_sounds_told(out, sizeof out);
        if (n) return bloodcast_text_of(out, n);
        usleep(1000);
    }
    return nil;
}
static NSString *asked(uint64_t what, const char *uid) { bloodcast_sounds_ask(what, (const uint8_t *)uid, strlen(uid)); return told(); }

int main(void) {
    @autoreleasepool {
        CHECK([asked(0, "") isEqual:@"here\nout\t1\tspeakers\tSpeakers\nout\t0\tpods\tAda’s Air Pods\nout\t0\tjoined\tMulti-Output Device\nin\t1\tpods\tAda’s Air Pods\n"], "the list is not what can be chosen");
        CHECK([asked(1, "pods") isEqual:@"done"] && g_out == 12 && g_alerts == 12 && g_in == 12, "the alerts did not follow the sound");
        CHECK([asked(1, "joined") isEqual:@"done"] && g_out == 15 && g_alerts == 12, "alerts went to a device that takes none");
        CHECK([asked(1, "speakers") isEqual:@"done"] && g_out == 11 && g_alerts == 12, "alerts with a device of their own were moved");
        g_sets = 0;
        for (const char **uid = (const char *[]){"nobody", "hidden", "odd", "", NULL}; *uid; uid++) CHECK([asked(1, *uid) isEqual:@"gone"], "a device was chosen that is not offered");
        CHECK([asked(2, "speakers") isEqual:@"gone"], "a speaker was listened with");
        g_made[1].gone = true;
        CHECK([asked(1, "pods") isEqual:@"gone"] && g_sets == 0, "a device that went away changed something");
        g_made[1].gone = false;

        // A device that hangs holds nobody up, and is not chosen once nobody waits any more.
        g_hangs = true;
        CFAbsoluteTime t = CFAbsoluteTimeGetCurrent();
        bloodcast_sounds_ask(1, (const uint8_t *)"pods", 4);
        uint8_t out[8];
        CHECK(!bloodcast_sounds_told(out, sizeof out) && CFAbsoluteTimeGetCurrent() - t < 0.1, "a device that hangs was waited for");
        CHECK([told() isEqual:@"late"], "nobody was told that the device does not answer");
        g_hangs = false;
        usleep(200000);
        CHECK(g_sets == 0 && g_out == 11, "a device was chosen long after that");

        g_real = true;
        NSString *here = asked(0, "");
        CHECK([here hasPrefix:@"here\n"], "the devices of this Mac were not listed");
        for (NSString *line in [[here substringFromIndex:5] componentsSeparatedByString:@"\n"]) CHECK(!line.length || [line componentsSeparatedByString:@"\t"].count == 4, "a line is damaged");
        CHECK(g_sets == 0, "listing set something");
        printf("sounds ok, %lu here\n", [here componentsSeparatedByString:@"\n"].count - 2);
    }
    return 0;
}
