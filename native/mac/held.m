// Which key is held in the palette without any other, and how its glass gives way to one that does nothing.
#import <AppKit/AppKit.h>
#include "shared.h"

// 1 while that is Command. Blood has no message for it, so the first call begins to listen for keys such as this.
uint64_t bloodcast_holds_command(void) {
    static id monitor;
    if (!monitor) {
        monitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskFlagsChanged handler:^NSEvent *(NSEvent *e) {
            bloodcast_wake_loop();
            return e;
        }];
    }
    const NSEventModifierFlags all = NSEventModifierFlagCommand | NSEventModifierFlagShift | NSEventModifierFlagOption | NSEventModifierFlagControl;
    return bloodcast_palette_window().isKeyWindow && (NSEvent.modifierFlags & all) == NSEventModifierFlagCommand;
}

void bloodcast_nudge(void) { bloodcast_liquid_push(bloodcast_palette_window(), 1); }
