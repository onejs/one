#import "PeachContainerHosts.h"
#import "PeachEffects.h"
#import "PeachMenu.h"
#import "PeachNavigation.h"
#import "PeachPager.h"
#import "PeachScroll.h"
#import "PeachSheet.h"
#import "PeachSplitView.h"
#import "PeachSwiftUI.h"
#import "PeachSwipeActions.h"
#import "PeachTabs.h"
#import "PeachTextarea.h"
#import "PeachToolbar.h"
#if PEACH_ONE_KEYBOARD
#import "PeachKeyboardViews.h"
#endif
#if ONE_GROUP_VIDEO
#import "PeachPictureInPicture.h"
#import "PeachVideo.h"
#endif
#if ONE_GROUP_MEDIA
#import "PeachCamera.h"
#endif

// keep keyboard, video and camera combinations out of the large mount file.
id<PeachContainer> PeachCreateContainer(NSString* kind, peach_core* core, peach_node node) {
  if ([kind isEqualToString:@"zoomSource"] || [kind isEqualToString:@"zoomAlignment"])
    return [[PeachZoomContainer alloc] initWithAlignment:[kind isEqualToString:@"zoomAlignment"]];
  if ([kind isEqualToString:@"toolbarItem"] || [kind isEqualToString:@"menuAction"])
    return [[PeachToolbarEntry alloc] initWithKind:kind];
#if PEACH_ONE_KEYBOARD
  if ([kind hasPrefix:@"keyboard"] || [kind isEqualToString:@"overKeyboard"])
    return [[PeachKeyboardViews alloc] initWithKind:kind];
#endif
#if ONE_GROUP_VIDEO
  if ([kind isEqualToString:@"video"])
    return [[PeachVideo alloc] initWithCore:core node:node];
#endif
  if ([kind isEqualToString:@"swiftUI"])
    return [PEACH_SWIFTUI_CLASS(PeachSwiftUI, @"PeachSwiftUI") new];
  static NSDictionary<NSString*, Class>* kinds = @{
    @"stack": PeachNavigation.class, @"tabs": PeachTabs.class, @"splitView": PeachSplitView.class,
    @"menu": PeachMenu.class, @"contextMenu": PeachContextMenu.class, @"swipeActions": PeachSwipeActions.class,
    @"scrollScope": PeachScrollScope.class, @"refreshControl": PeachRefreshControl.class,
    @"sheet": PeachSheet.class, @"toolbar": PeachToolbar.class, @"pager": PeachPager.class,
#if ONE_GROUP_VIDEO
    @"pictureInPicture": PeachPictureInPicture.class,
#endif
#if ONE_GROUP_MEDIA
    @"camera": PeachCamera.class,
#endif
  };
  NSCAssert(kinds[kind], @"container kind %@ has no UIKit host", kind);
  return [kinds[kind] new];
}

BOOL PeachContainerIsSafeAreaFree(id<PeachContainer> container) {
  if ([container isKindOfClass:PeachSwiftUIClassIfLoaded()])
    return static_cast<PeachSwiftUI*>(container).safeAreaFree;
  return [container isKindOfClass:PeachSwipeActions.class] ||
         [container isKindOfClass:PeachMenu.class] ||
         [container isKindOfClass:PeachContextMenu.class] ||
         [container isKindOfClass:PeachMask.class] ||
         [container isKindOfClass:PeachBlur.class] ||
         [container isKindOfClass:PeachEdgeFade.class] ||
         [container isKindOfClass:PeachZoomContainer.class] ||
         [container isKindOfClass:PeachToolbarEntry.class] ||
         [container isKindOfClass:PeachRefreshControl.class] ||
#if ONE_GROUP_VIDEO
         [container isKindOfClass:PeachVideo.class] ||
#endif
         [container isKindOfClass:PeachTextarea.class];
}
