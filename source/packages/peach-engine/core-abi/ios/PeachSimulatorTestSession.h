#import <TargetConditionals.h>

#if TARGET_OS_SIMULATOR
#import <UIKit/UIKit.h>

@interface PeachSimulatorTestSession : NSObject
@property(nonatomic, copy) NSString* route;
- (instancetype)initWithWindow:(UIWindow*)window
                    pendingWork:(NSString* (^)(BOOL images))pendingWork
                  keyboardFrame:(CGRect (^)(void))keyboardFrame;
- (void)close;
- (void)touchPhase:(UITouchPhase)phase;
@end

BOOL PeachSimulatorTestActive(UIView* view);
// what `one test` launched this app with, nil in an app without diagnostics
NSString* PeachSimulatorTestValue(NSString* name);
void PeachSimulatorTestMenu(UIView* view, NSArray<UIMenuElement*>* items);
#endif
