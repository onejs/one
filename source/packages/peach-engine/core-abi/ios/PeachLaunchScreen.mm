#import "PeachLaunchScreen.h"
#include <atomic>

static std::atomic_bool preventAutoHide{false};
static UIView* launchView;
static NSMutableArray<dispatch_block_t>* afterRelease;

static void releaseLaunchScreen(BOOL fade) {
  UIView* view = launchView;
  if (!view) return;
  launchView = nil;
  NSArray<dispatch_block_t>* callbacks = afterRelease;
  afterRelease = nil;
  for (dispatch_block_t callback in callbacks) callback();

  if (fade) {
    [UIView animateWithDuration:0.25 animations:^{ view.alpha = 0; }
      completion:^(BOOL finished) { [view removeFromSuperview]; }];
  } else {
    [view removeFromSuperview];
  }
}

void PeachHoldLaunchScreen(UIWindow* window) {
  if (launchView) return;
  NSString* name = [NSBundle.mainBundle objectForInfoDictionaryKey:@"UILaunchStoryboardName"];
  if (name) {
    UIStoryboard* storyboard = [UIStoryboard storyboardWithName:name bundle:NSBundle.mainBundle];
    launchView = storyboard.instantiateInitialViewController.view;
  } else {
    // the app shell emits an empty UILaunchScreen for the system background.
    launchView = [UIView new];
    launchView.backgroundColor = UIColor.systemBackgroundColor;
  }
  launchView.frame = window.bounds;
  launchView.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
  launchView.accessibilityViewIsModal = YES;
  [window addSubview:launchView];
}

void PeachReloadLaunchScreen(UIWindow* window) {
  preventAutoHide.store(false);
  PeachHoldLaunchScreen(window);
}

void PeachLaunchScreenDidMount(UIWindow* window) {
  if (launchView.superview == window && !preventAutoHide.load()) releaseLaunchScreen(NO);
}

extern "C" void OneLaunchScreenPreventAutoHide(void) {
  preventAutoHide.store(true);
}

extern "C" void OneLaunchScreenHide(BOOL fade) {
  dispatch_async(dispatch_get_main_queue(), ^{ releaseLaunchScreen(fade); });
}

extern "C" void OneLaunchScreenAfterRelease(dispatch_block_t callback) {
  dispatch_async(dispatch_get_main_queue(), ^{
    if (!launchView) {
      callback();
      return;
    }
    if (!afterRelease) afterRelease = [NSMutableArray new];
    [afterRelease addObject:callback];
  });
}
