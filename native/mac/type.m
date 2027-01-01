// The letters of Bloodcast on a Mac: the system's own font.
#import <CoreText/CoreText.h>
#include <dlfcn.h>
#include <os/lock.h>
#include "shared.h"

static NSFont *system_font(CGFloat pt, int role) {
    CGFloat weight = (const CGFloat[]){NSFontWeightRegular, NSFontWeightMedium, NSFontWeightSemibold, NSFontWeightBold}[k_type[role].weight];
    return k_type[role].even ? [NSFont monospacedDigitSystemFontOfSize:pt weight:weight] : [NSFont systemFontOfSize:pt weight:weight];
}

// The languages that letters are shaped for: the one of Bloodcast, and then the ones of macOS. Chinese, Japanese and Korean
// write the same characters differently.
static NSArray<NSString *> *read_languages(void) {
    uint32_t turn;
    const char *language = bloodcast_language(&turn);
    NSArray<NSString *> *others = NSLocale.preferredLanguages;
    return *language ? [@[@(language)] arrayByAddingObjectsFromArray:others] : others;
}

// What the letters of `role` are at any size.
static NSFontDescriptor *look_of(int role) {
    static NSFontDescriptor *all[TYPES];
    static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
    static uint32_t made_in; // One more than the turn of the language, so that 0 is none.
    uint32_t turn;
    bloodcast_language(&turn);
    os_unfair_lock_lock(&lock);
    if (made_in != turn + 1) {
        made_in = turn + 1;
        for (int i = 0; i < TYPES; i++) {
            NSFont *plain = system_font(13, i);
            NSArray *others = CFBridgingRelease(CTFontCopyDefaultCascadeListForLanguages((__bridge CTFontRef)plain, (__bridge CFArrayRef)read_languages()));
            all[i] = others ? [plain.fontDescriptor fontDescriptorByAddingAttributes:@{(id)kCTFontCascadeListAttribute: others}] : plain.fontDescriptor;
        }
    }
    NSFontDescriptor *look = all[role];
    os_unfair_lock_unlock(&lock);
    return look;
}

NSFont *bloodcast_font(CGFloat pt, int role) { return [NSFont fontWithDescriptor:look_of(role) size:pt] ?: system_font(pt, role); }

// Blood can only ask for a font by its name, and then has neither digits that are all as wide nor the letters of the chosen
// language. So this is found before CoreText's own by what is linked with it, and answers for the names that type.blood gives.
CTFontDescriptorRef CTFontDescriptorCreateMatchingFontDescriptor(CTFontDescriptorRef want, CFSetRef needs) {
    @autoreleasepool {
        NSString *name = CFBridgingRelease(CTFontDescriptorCopyAttribute(want, kCTFontFamilyNameAttribute));
        int role = [name hasPrefix:@"Bloodcast "] ? [name substringFromIndex:10].intValue : -1;
        if (role >= 0 && role < TYPES) return (CTFontDescriptorRef)CFBridgingRetain(look_of(role));
    }
    CTFontDescriptorRef (*find)(CTFontDescriptorRef, CFSetRef) = dlsym(RTLD_NEXT, "CTFontDescriptorCreateMatchingFontDescriptor");
    return find ? find(want, needs) : NULL;
}
