// Has the native code take this Mac for one with macOS 15.0 when BLOODCAST_MACOS_15 is set. Linked into a check, these come before the real ones.
#import <Foundation/Foundation.h>
#include <dlfcn.h>

static bool is_older(void) { return getenv("BLOODCAST_MACOS_15") != NULL; }

int32_t __isPlatformVersionAtLeast(uint32_t platform, uint32_t major, uint32_t minor, uint32_t patch);
int32_t __isPlatformVersionAtLeast(uint32_t platform, uint32_t major, uint32_t minor, uint32_t patch) {
    (void)platform;
    NSOperatingSystemVersion asked = { major, minor, patch };
    return is_older() ? major < 15 || (major == 15 && !minor && !patch) : [NSProcessInfo.processInfo isOperatingSystemAtLeastVersion:asked];
}

Class NSClassFromString(NSString *name) {
    static Class (*real)(NSString *);
    if (!real) real = dlsym(RTLD_NEXT, "NSClassFromString");
    return is_older() && [name hasPrefix:@"NSGlassEffect"] ? Nil : real(name);
}
