#pragma once
#import <AppKit/AppKit.h>

// the window as it looked before an appearance change, in a child window over all of it,
// titlebar included, until the app has restyled.
@interface PeachMacWindowHold : NSObject {
@protected
  NSWindow* _held;
  id _heldImage;
  NSView* _heldFrame;
  int _heldTicks;
}
- (BOOL)holdWindow:(NSWindow*)window;
- (BOOL)holdWindow:(NSWindow*)window includingHold:(BOOL)includingHold;
// counts one drawn frame; YES while the hold needs another
- (BOOL)settleHold;
- (void)releaseHold;
@end
