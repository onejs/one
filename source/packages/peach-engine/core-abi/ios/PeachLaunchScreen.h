#import <UIKit/UIKit.h>

void PeachHoldLaunchScreen(UIWindow* window);
void PeachReloadLaunchScreen(UIWindow* window);
void PeachLaunchScreenDidMount(UIWindow* window);
FOUNDATION_EXPORT void OneLaunchScreenPreventAutoHide(void);
FOUNDATION_EXPORT void OneLaunchScreenHide(BOOL fade);
FOUNDATION_EXPORT void OneLaunchScreenAfterRelease(dispatch_block_t callback);
