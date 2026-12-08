#import <UIKit/UIKit.h>
#include "../peach_core_keyboard.h"

@interface PeachKeyboard : NSObject
@property(nonatomic, weak) UIWindow* window;
@property(nonatomic) peach_core* core;
// mounts the core now, with the motion UIKit is animating the keyboard with, if any.
@property(nonatomic, copy) void (^mount)(CAPropertyAnimation* motion);
// the visible keyboard in root view points, empty while hidden
@property(nonatomic, readonly) CGRect frame;
- (void)listenersChanged:(NSInteger)delta;
- (void)bindCore:(peach_core*)core root:(UIView*)root;
- (void)focus:(UIView<UITextInput>*)input dismissPadding:(CGFloat)padding;
- (void)blur:(UIView<UITextInput>*)input;
- (void)reveal;
- (void)dismiss;
- (void)refocus;
@end

#ifdef __cplusplus
namespace facebook::jsi { class Runtime; }
namespace peach { void installKeyboard(facebook::jsi::Runtime&, PeachKeyboard*); }
#endif
