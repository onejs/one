#import <UIKit/UIKit.h>

// uikit's own button behind a button element's content, while the core says the page leaves it to the system
@interface PeachSystemButton : UIButton
+ (instancetype)systemButton;
// the bits of peach_system_button
- (void)showState:(uint32_t)state;
@end
