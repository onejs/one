#import "PeachSystemButton.h"
#include "../peach_core_css.h"

@implementation PeachSystemButton
+ (instancetype)systemButton {
  // the page takes the tap and is what accessibility reads
  PeachSystemButton* button =
      [self buttonWithConfiguration:UIButtonConfiguration.borderedButtonConfiguration primaryAction:nil];
  button.userInteractionEnabled = NO;
  button.accessibilityElementsHidden = YES;
  return button;
}
- (void)showState:(uint32_t)state {
  const BOOL pressed = (state & PEACH_SYSTEM_BUTTON_PRESSED) != 0;
  const BOOL enabled = !(state & PEACH_SYSTEM_BUTTON_DISABLED);
  if (self.highlighted != pressed) self.highlighted = pressed;
  if (self.enabled != enabled) self.enabled = enabled;
}
@end
