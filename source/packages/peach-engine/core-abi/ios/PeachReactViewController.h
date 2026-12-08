#import <UIKit/UIKit.h>

NS_ASSUME_NONNULL_BEGIN
@class PeachJSC;

@protocol PeachInputRoot <NSObject>
@property(nonatomic, weak, readonly) PeachJSC* runtime;
@property(nonatomic, readonly) UIView* inputCoordinateView;
@end

@interface PeachInputView : UIView <PeachInputRoot>
@property(nonatomic, weak) PeachJSC* runtime;
@property(nonatomic) CGPoint coreOrigin;
@end

@interface PeachReactViewController : UIViewController
@property(nonatomic, copy, nullable) void (^onError)(NSString* message);
@property(nonatomic, copy, nullable) NSString* _Nullable (^onNavigate)(NSString* operation, NSString* path);
- (void)prewarmForLaunch;
- (void)startIfWindowReady;
- (void)startHeadless;
- (UIView*)viewForPortal:(NSString*)name;
- (void)setRouteRequests:(NSString*)requests;
- (void)reload;
- (void)windowGeometryChanged:(UIWindow*)window;
- (void)setSystemBarStyle:(UIStatusBarStyle)style animated:(BOOL)animated;
- (void)setSystemBarHidden:(BOOL)hidden animation:(UIStatusBarAnimation)animation;
@end

// batches each event's touch phases for the core's input views
@interface PeachInputWindow : UIWindow
@end

void PeachBuildCommandMenu(id<UIMenuBuilder> builder);

NS_ASSUME_NONNULL_END

#if PEACH_PLAIN_IOS
// warms text input once, after launch, when the app first mounts a text control
FOUNDATION_EXPORT void PeachWarmKeyboardInputService(UIView* root);
#endif
