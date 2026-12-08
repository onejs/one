#import <UIKit/UIKit.h>
@class PeachReactViewController;

@interface PeachSystemBars : NSObject
@property(nonatomic, copy) void (^event)(NSString* name, NSDictionary* payload);
- (instancetype)initWithController:(PeachReactViewController*)controller;
- (CGFloat)height;
- (void)style:(UIStatusBarStyle)style animated:(BOOL)animated;
- (void)hidden:(BOOL)hidden animation:(UIStatusBarAnimation)animation;
- (void)listenersChanged:(NSInteger)delta;
@end

#ifdef __cplusplus
namespace facebook::jsi { class Runtime; }
namespace peach { void installSystemBars(facebook::jsi::Runtime&, PeachSystemBars*); }
#endif
