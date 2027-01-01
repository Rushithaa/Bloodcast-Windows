// Checks that a sound device that does not answer never holds up Bloodcast, and that what was asked of it is not done much later. The
// device is made up: the sound of this Mac stays as it is.
#import "../../native/mac/shared.h"
#import <CoreAudio/CoreAudio.h>
#import <AudioToolbox/AudioToolbox.h>
#include <objc/runtime.h>
#include <stdatomic.h>
#include "stand_ins.inc"

int64_t bloodcast_volume(uint64_t what, uint64_t amount);
uint64_t bloodcast_volume_told(uint8_t *out, size_t cap);
int64_t bloodcast_target(void) { return 0; }

// The device hangs, in the first call that comes, or in each until that is over.
static _Atomic bool g_hangs, g_first;
static _Atomic int g_stuck;
static _Atomic int g_changes;
static Float32 g_volume = 0.5f;

OSStatus AudioObjectGetPropertyData(AudioObjectID o, const AudioObjectPropertyAddress *a, UInt32 n, const void *q, UInt32 *size, void *out) {
    (void)o, (void)n, (void)q;
    if (atomic_exchange(&g_first, false)) { g_stuck++; while (g_stuck) usleep(1000); }
    while (g_hangs) usleep(1000);
    if (a->mSelector == kAudioHardwareServiceDeviceProperty_VirtualMainVolume) *(Float32 *)out = g_volume;
    else *(UInt32 *)out = a->mSelector != kAudioDevicePropertyMute, *size = 4;
    return noErr;
}
OSStatus AudioObjectSetPropertyData(AudioObjectID o, const AudioObjectPropertyAddress *a, UInt32 n, const void *q, UInt32 size, const void *in) {
    (void)o, (void)n, (void)q, (void)size;
    if (a->mSelector == kAudioHardwareServiceDeviceProperty_VirtualMainVolume) g_volume = *(const Float32 *)in;
    g_changes++;
    return noErr;
}
OSStatus AudioObjectIsPropertySettable(AudioObjectID o, const AudioObjectPropertyAddress *a, Boolean *may) { (void)o, (void)a; *may = true; return noErr; }

#define CHECK(ok, what) do { if (!(ok)) { printf("system: %s (line %d)\n", what, __LINE__); return 1; } } while (0)

static NSString *told(void) {
    uint8_t out[40];
    uint64_t n = bloodcast_volume_told(out, sizeof out);
    return n ? bloodcast_text_of(out, n) : nil;
}

int main(void) {
    @autoreleasepool {
        CHECK(bloodcast_volume(0, 40) == 40 && bloodcast_volume(1, 6) == 46 && bloodcast_volume(2, 6) == 40, "the volume did not change");
        CHECK(bloodcast_volume(3, 0) == -1, "the sound did not go off");
        CHECK(!told(), "something was told that was known at once");

        // Headphones that are just connecting: it changes, and the volume is told then.
        g_hangs = true, g_changes = 0;
        CFAbsoluteTime t = CFAbsoluteTimeGetCurrent();
        CHECK(bloodcast_volume(0, 40) == -3 && !told(), "a device that hangs answered");
        CHECK(CFAbsoluteTimeGetCurrent() - t < 0.3, "a device that hangs was waited for");
        g_hangs = false;
        usleep(100000);
        CHECK([told() isEqual:@"0\t40"] && !told(), "nobody was told the volume, or twice");

        // One call that never comes back.
        g_first = true, g_changes = 0;
        CHECK(bloodcast_volume(1, 6) == -3 && bloodcast_volume(1, 6) == -3, "a device that hangs answered");
        usleep(2100000);
        CHECK([told() isEqual:@"1\t-4"] && !told(), "nobody was told that the device does not answer");
        CHECK(bloodcast_volume(0, 30) == 30, "one call that hangs keeps every later one from changing the sound");
        g_changes = 0;
        g_stuck = 0;
        usleep(200000);
        CHECK(g_changes == 0 && bloodcast_volume(0, 30) == 30, "the sound changed long after it was asked for");
    }
    puts("system ok");
    return 0;
}
