// The guide to a permission of macOS: allow.m has its window, allow_scene.m the pictures in it.
#import "shared.h"
#import <QuartzCore/QuartzCore.h>
#include "allow_place.h"

// What macOS itself calls something on the page, in the language of macOS, or nil where it has no such name.
NSString *bloodcast_apple_word(NSString *key);

// The size at which `words` are no wider than `wide`: `pt`, or a little less in a language that needs more room.
CGFloat bloodcast_fits(NSString *words, CGFloat pt, int role, CGFloat wide);

// The picture of what to do next. All that moves in it is moved by macOS, and costs Bloodcast nothing.
@interface BloodcastScene : NSView
- (void)show:(int)step by_hand:(bool)by_hand switches:(bool)switches;
// So many of the locks are open.
- (void)open:(int)oks;
@end
