#import "PeachNavigation.h"
#import <objc/runtime.h>
#import "PeachDiagnostics.h"
#import "PeachGestures.h"
#import "PeachHeaderSearch.h"
#import "PeachImage.h"
#import "PeachMenu.h"
#import "PeachMount.h"
#import "PeachSafeArea.h"
#import "PeachScroll.h"
#import "PeachSheet.h"
#import "PeachTableList.h"
#import "PeachTabs.h"
#import "PeachToolbar.h"
#import "PeachViewPool.h"
#if PEACH_NATIVE_WEBGPU
#import "PeachWorldPlayer.h"
#endif
#include "One-Swift.h"
#include "PeachSwiftUILink.h"
#include "../../native/core/input/touch_action.h"

using peach_container::StackHeader;
using peach_container::StackHeaderItem;
using peach_container::StackRoute;

static NSInteger routeOverrides, routeStatusBarHiddenOverrides, routeWindowOverrides;

static void countRouteOverrides(const peach_container::StackWindowTraits& traits, NSInteger delta) {
  if (traits == peach_container::StackWindowTraits{}) return;
  routeOverrides += delta;
  if (traits.statusBarHidden) routeStatusBarHiddenOverrides += delta;
  if (traits.orientation || traits.autoHideHomeIndicator) routeWindowOverrides += delta;
}

@interface PeachRouteController : UIViewController <PeachScrollScreen, UIPopoverPresentationControllerDelegate, UISheetPresentationControllerDelegate> {
 @public
  StackHeader header;
  peach_container::StackWindowTraits windowTraits;
  peach_container::StackColors colors;
  std::optional<peach_container::StackGestureDistance> gestureResponseDistance;
  peach_node routeNode;
  peach_core* cssCore;
  // bumped when the header or colors change, so a cached appearance knows to rebuild
  NSUInteger headerRevision;
}
@property(nonatomic, copy) NSString* routeKey;
@property(nonatomic, copy) NSString* routeName;
@property(nonatomic) UIView* contentView;
@property(nonatomic) UINavigationController* modalNavigation;
@property(nonatomic) UIViewController* contentController;
@property(nonatomic) BOOL headerHidden;
@property(nonatomic) BOOL headerApplied;
@property(nonatomic) BOOL windowTraitsApplied;
@property(nonatomic, copy) void (^changed)(NSString*, BOOL);
@property(nonatomic) BOOL gestureEnabled;
@property(nonatomic) BOOL keyboardHandlingEnabled;
@property(nonatomic, copy) NSNumber* fullScreenGestureEnabled;
@property(nonatomic) BOOL verticalGesture;
@property(nonatomic) BOOL fullScreenGestureShadowEnabled;
@property(nonatomic) BOOL animationMatchesGesture;
@property(nonatomic, copy) NSDictionary* scrollEdgeEffects;
@property(nonatomic, weak) UIScrollView* effectsScrollView;
@property(nonatomic, copy) NSDictionary* appliedScrollEdgeEffects;
@property(nonatomic) BOOL guardsRemoval;
@property(nonatomic) BOOL skipAnimation;
@property(nonatomic, copy) NSString* animation;
@property(nonatomic, copy) NSString* transitionPreset;
@property(nonatomic) NSTimeInterval animationDuration;
@property(nonatomic) BOOL replaceWithPop;
@property(nonatomic) PeachStackSheetConfiguration* sheetConfiguration;
@property(nonatomic, copy) void (^dismissed)(void);
@property(nonatomic, copy) void (^dismissRequested)(void);
@property(nonatomic, copy) void (^detentChanged)(NSInteger);
@property(nonatomic, copy) NSNumber* adaptivePresentation;
@property(nonatomic, copy) NSString* transitionDelegateName;
@property(nonatomic, strong) NSObject* routeTransitionDelegate;
@property(nonatomic) PeachZoomTransition* zoom;
@property(nonatomic) PeachHeaderSearch* search;
@property(nonatomic, weak) UIScrollView* headerScrollView;
@property(nonatomic, weak) UIScrollView* expandedScrollView;
@property(nonatomic) BOOL searchRested;
@end

static peach_node routeNode(double node) { return peach_node(node); }

static UIBarButtonItem* routeBarItem(UIViewController* source, NSString* identifier) {
  if ([source isKindOfClass:UINavigationController.class])
    source = static_cast<UINavigationController*>(source).topViewController;
  if ([source isKindOfClass:PeachRouteController.class]) {
    UINavigationController* nested = static_cast<PeachRouteController*>(source).modalNavigation;
    if (nested) source = nested.topViewController;
  }
  if (@available(iOS 26.0, *)) {
    for (NSArray<UIBarButtonItem*>* items in @[source.navigationItem.leftBarButtonItems ?: @[],
        source.navigationItem.rightBarButtonItems ?: @[], source.toolbarItems ?: @[]])
      for (UIBarButtonItem* item in items)
        if ([item.identifier isEqualToString:identifier]) return item;
  }
  return nil;
}

static NSNumber* routePresentationStyle(const std::optional<std::string>& name) {
  NSString* presentation = PeachRecordString(name);
  static NSDictionary<NSString*, NSNumber*>* styles = @{
    @"modal": @(UIModalPresentationAutomatic),
    @"pageSheet": @(UIModalPresentationPageSheet),
    @"fullScreenModal": @(UIModalPresentationFullScreen),
    @"formSheet": @(UIModalPresentationFormSheet),
    @"transparentModal": @(UIModalPresentationOverFullScreen),
    @"containedModal": @(UIModalPresentationCurrentContext),
    @"containedTransparentModal": @(UIModalPresentationOverCurrentContext),
    @"popover": @(UIModalPresentationPopover),
    @"custom": @(UIModalPresentationCustom),
    @"none": @(UIModalPresentationNone),
  };
  return presentation ? styles[presentation] : nil;
}

// a route's window trait by its react navigation name, as the stack record carries it
static id routeTrait(const peach_container::StackWindowTraits& traits, NSString* name) {
  if ([name isEqualToString:@"statusBarStyle"]) return PeachRecordString(traits.statusBarStyle);
  if ([name isEqualToString:@"statusBarAnimation"]) return PeachRecordString(traits.statusBarAnimation);
  if ([name isEqualToString:@"orientation"]) return PeachRecordString(traits.orientation);
  if ([name isEqualToString:@"statusBarHidden"])
    return traits.statusBarHidden ? @(*traits.statusBarHidden) : nil;
  if ([name isEqualToString:@"autoHideHomeIndicator"])
    return traits.autoHideHomeIndicator ? @(*traits.autoHideHomeIndicator) : nil;
  return nil;
}

static PeachRouteController* routeWithTrait(UIViewController* owner, NSString* name, BOOL includePresented) {
  if (includePresented) {
    UIViewController* presented = owner.presentedViewController;
    if ([presented isKindOfClass:PeachRouteController.class] && !presented.isBeingDismissed)
      return routeWithTrait(presented, name, YES);
  }
  UIViewController* selected = nil;
  if ([owner isKindOfClass:UINavigationController.class])
    selected = static_cast<UINavigationController*>(owner).topViewController;
  else if ([owner isKindOfClass:UITabBarController.class])
    selected = static_cast<UITabBarController*>(owner).selectedViewController;
  if (selected) return routeWithTrait(selected, name, includePresented);
  NSArray<UIViewController*>* children = owner.childViewControllers;
  for (NSUInteger count = children.count; count > 0; --count) {
    UIViewController* child = children[count - 1];
    UIView* view = child.viewIfLoaded;
    if (!view.window || view.hidden) continue;
    if (PeachRouteController* route = routeWithTrait(child, name, includePresented)) return route;
  }
  if (![owner isKindOfClass:PeachRouteController.class]) return nil;
  PeachRouteController* route = static_cast<PeachRouteController*>(owner);
  return routeTrait(route->windowTraits, name) ? route : nil;
}

NSNumber* PeachRouteWindowTrait(UIViewController* owner, NSString* name) {
  if (!routeOverrides) return nil;
  if (!routeStatusBarHiddenOverrides && [name isEqualToString:@"statusBarHidden"]) return nil;
  const BOOL windowTrait = [name isEqualToString:@"orientation"] || [name isEqualToString:@"autoHideHomeIndicator"];
  if (windowTrait && !routeWindowOverrides) return nil;
  PeachRouteController* route = routeWithTrait(owner, name, windowTrait);
  id value = route ? routeTrait(route->windowTraits, name) : nil;
  if ([name isEqualToString:@"statusBarStyle"] && value) {
    const BOOL darkUI = route.traitCollection.userInterfaceStyle == UIUserInterfaceStyleDark;
    const BOOL lightBar = [value isEqualToString:@"light"] || ([value isEqualToString:@"auto"] && darkUI) ||
      ([value isEqualToString:@"inverted"] && !darkUI);
    return @(lightBar ? UIStatusBarStyleLightContent : UIStatusBarStyleDarkContent);
  }
  if ([name isEqualToString:@"statusBarAnimation"] && value)
    return @([value isEqualToString:@"slide"] ? UIStatusBarAnimationSlide :
      [value isEqualToString:@"none"] ? UIStatusBarAnimationNone : UIStatusBarAnimationFade);
  if ([name isEqualToString:@"orientation"] && value) {
    static NSDictionary* masks = @{
      @"all": @(UIInterfaceOrientationMaskAll),
      @"portrait": @(UIInterfaceOrientationMaskPortrait | UIInterfaceOrientationMaskPortraitUpsideDown),
      @"portrait_up": @(UIInterfaceOrientationMaskPortrait),
      @"portrait_down": @(UIInterfaceOrientationMaskPortraitUpsideDown),
      @"landscape": @(UIInterfaceOrientationMaskLandscape),
      @"landscape_left": @(UIInterfaceOrientationMaskLandscapeLeft),
      @"landscape_right": @(UIInterfaceOrientationMaskLandscapeRight),
    };
    return masks[value] ?: @(route.traitCollection.userInterfaceIdiom == UIUserInterfaceIdiomPad
      ? UIInterfaceOrientationMaskAll : UIInterfaceOrientationMaskAllButUpsideDown);
  }
  return value;
}

static char kPeachAppliedWindowTraitsKey;

void PeachUpdateRouteWindowTraits(UIViewController* owner, BOOL animated) {
  UIWindow* window = owner.viewIfLoaded.window;
  UIViewController* root = window.rootViewController;
  if (!root) return;
  NSDictionary* previous = objc_getAssociatedObject(window, &kPeachAppliedWindowTraitsKey);
  if (!routeOverrides && !previous) return;
  UIViewController* presented = root;
  while (presented.presentedViewController && !presented.presentedViewController.isBeingDismissed)
    presented = presented.presentedViewController;
  id statusBarStyle = PeachRouteWindowTrait(presented, @"statusBarStyle") ?: NSNull.null;
  id statusBarHidden = PeachRouteWindowTrait(presented, @"statusBarHidden") ?: NSNull.null;
  NSNumber* autoHide = PeachRouteWindowTrait(root, @"autoHideHomeIndicator") ?: @NO;
  id orientations = PeachRouteWindowTrait(root, @"orientation") ?: NSNull.null;
  NSNumber* presentedPtr = @((unsigned long long)(uintptr_t)presented);
  const BOOL presentedChanged = previous && ![previous[@"presented"] isEqual:presentedPtr];
  const BOOL hasStatusBar = statusBarStyle != NSNull.null || statusBarHidden != NSNull.null ||
    (previous && (previous[@"style"] != NSNull.null || previous[@"hidden"] != NSNull.null));
  const BOOL statusBarChanged = hasStatusBar && (!previous || presentedChanged ||
    ![previous[@"style"] isEqual:statusBarStyle] || ![previous[@"hidden"] isEqual:statusBarHidden]);
  const BOOL hasAutoHide = autoHide.boolValue || (previous && [previous[@"autoHide"] boolValue]);
  const BOOL homeIndicatorChanged = hasAutoHide && (!previous || presentedChanged ||
    ![previous[@"autoHide"] isEqual:autoHide]);
  const BOOL hasOrientation = orientations != NSNull.null ||
    (previous && previous[@"orientation"] != NSNull.null);
  const BOOL orientationChanged = hasOrientation && (!previous || presentedChanged ||
    ![previous[@"orientation"] isEqual:orientations]);
  objc_setAssociatedObject(window, &kPeachAppliedWindowTraitsKey, routeOverrides ? @{
    @"style": statusBarStyle,
    @"hidden": statusBarHidden,
    @"autoHide": autoHide,
    @"orientation": orientations,
    @"presented": presentedPtr,
  } : nil, OBJC_ASSOCIATION_COPY_NONATOMIC);
  if (statusBarChanged) {
    void (^updateStatusBar)(void) = ^{
      [root setNeedsStatusBarAppearanceUpdate];
      if (presented != root) [presented setNeedsStatusBarAppearanceUpdate];
    };
    NSNumber* animation = PeachRouteWindowTrait(presented, @"statusBarAnimation");
    if (animated && animation.integerValue != UIStatusBarAnimationNone)
      [UIView animateWithDuration:0.4 animations:updateStatusBar];
    else updateStatusBar();
  }
  if (homeIndicatorChanged) {
    [root setNeedsUpdateOfHomeIndicatorAutoHidden];
    if (presented != root) [presented setNeedsUpdateOfHomeIndicatorAutoHidden];
  }
  if (orientationChanged) {
    [root setNeedsUpdateOfSupportedInterfaceOrientations];
    if (presented != root) [presented setNeedsUpdateOfSupportedInterfaceOrientations];
  }
  if (orientations != NSNull.null) {
    UIWindowScene* scene = window.windowScene;
    UIInterfaceOrientationMask mask = static_cast<UIInterfaceOrientationMask>([orientations unsignedIntegerValue]);
    UIInterfaceOrientation current;
    if (@available(iOS 26.0, *)) current = scene.effectiveGeometry.interfaceOrientation;
    else current = scene.interfaceOrientation;
    if (scene && mask && current != UIInterfaceOrientationUnknown && !(mask & (1 << current))) {
      UIWindowSceneGeometryPreferencesIOS* geometry = [[UIWindowSceneGeometryPreferencesIOS alloc] initWithInterfaceOrientations:mask];
      [scene requestGeometryUpdateWithPreferences:geometry errorHandler:nil];
    }
  }
}

@implementation PeachRouteController
- (void)dealloc {
  countRouteOverrides(windowTraits, -1);
}
- (void)viewDidLayoutSubviews {
  [super viewDidLayoutSubviews];
  [self expandLargeTitle];
  [self updateScrollEdgeEffects];
}
// a scroll view joins its header after uikit has measured the bar, which opens the large title
// collapsed. open it as a uikit list does: title expanded, a search field that hides out of sight.
- (void)expandLargeTitle {
  UIScrollView* scroll = self.headerScrollView;
  if (!scroll.window || !self->header.largeTitleEnabled.value_or(false)) return;
  const BOOL expanded = scroll == self.expandedScrollView;
  if (expanded && self.searchRested) return;
  const CGFloat top = scroll.adjustedContentInset.top;
  if (top == 0 || scroll.contentOffset.y != -top) return;
  UIViewController* screen = self.contentController ?: self;
  if (!expanded) {
    self.expandedScrollView = scroll;
    self.searchRested = NO;
    [screen.navigationController.navigationBar sizeToFit];
    return;
  }
  // the scroll view has the expanded bar's inset by this layout
  self.searchRested = YES;
  UINavigationItem* item = screen.navigationItem;
  UISearchBar* search = item.searchController.searchBar;
  if (item.hidesSearchBarWhenScrolling && search.window)
    scroll.contentOffset = CGPointMake(scroll.contentOffset.x, CGRectGetHeight(search.frame) - top);
}
- (void)updateScrollEdgeEffects {
  if (@available(iOS 26.0, *)) {
    if (!self.scrollEdgeEffects.count && !self.effectsScrollView) return;
    UIScrollView* scroll = nil;
    for (UIView* candidate = self.contentView; candidate; candidate = candidate.subviews.firstObject) {
      if (![candidate isKindOfClass:UIScrollView.class]) continue;
      if (PeachContainingController(candidate) == (self.contentController ?: self))
        scroll = static_cast<UIScrollView*>(candidate);
      break;
    }
    if (!scroll) return;
    if (scroll == self.effectsScrollView && [self.appliedScrollEdgeEffects isEqual:self.scrollEdgeEffects]) return;
    self.effectsScrollView = self.scrollEdgeEffects.count ? scroll : nil;
    self.appliedScrollEdgeEffects = self.scrollEdgeEffects;
    PeachApplyScrollEdgeEffects(scroll, self.scrollEdgeEffects);
  }
}
- (UIStatusBarStyle)preferredStatusBarStyle {
  NSNumber* style = PeachRouteWindowTrait(self, @"statusBarStyle");
  return style ? static_cast<UIStatusBarStyle>(style.integerValue) : [super preferredStatusBarStyle];
}
- (BOOL)prefersStatusBarHidden {
  NSNumber* hidden = PeachRouteWindowTrait(self, @"statusBarHidden");
  return hidden ? hidden.boolValue : [super prefersStatusBarHidden];
}
- (UIStatusBarAnimation)preferredStatusBarUpdateAnimation {
  NSNumber* animation = PeachRouteWindowTrait(self, @"statusBarAnimation");
  return animation ? static_cast<UIStatusBarAnimation>(animation.integerValue) : [super preferredStatusBarUpdateAnimation];
}
- (BOOL)prefersHomeIndicatorAutoHidden { return PeachRouteWindowTrait(self, @"autoHideHomeIndicator").boolValue; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations {
  NSNumber* orientations = PeachRouteWindowTrait(self, @"orientation");
  return orientations ? static_cast<UIInterfaceOrientationMask>(orientations.unsignedIntegerValue) : [super supportedInterfaceOrientations];
}
- (void)viewWillAppear:(BOOL)animated {
  [super viewWillAppear:animated];
  PeachClearTableSelectionsInView(self.viewIfLoaded ?: self.contentView, self.transitionCoordinator, animated);
  PeachUpdateRouteWindowTraits(self, animated);
  PeachDiagnosticRoute(PeachDiagnosticKind::TransitionIn, _routeName);
  if (self.changed) self.changed(@"transitionStart", NO);
}
- (void)viewDidAppear:(BOOL)animated {
  [super viewDidAppear:animated];
  PeachUpdateRouteWindowTraits(self, NO);
  PeachDiagnosticRoute(PeachDiagnosticKind::TransitionInEnd, _routeName);
  if (self.changed) self.changed(@"transitionEnd", NO);
}
- (void)viewWillDisappear:(BOOL)animated {
  [super viewWillDisappear:animated];
  id<UIViewControllerTransitionCoordinator> transition = self.transitionCoordinator;
  if (!self.isMovingFromParentViewController && !self.isBeingDismissed)
    PeachDeferTableReturnPreparationInView(self.viewIfLoaded, transition);
  PeachDiagnosticRoute(PeachDiagnosticKind::TransitionOut, _routeName);
  if (self.keyboardHandlingEnabled) [self.contentView endEditing:YES];
  if ((self.isMovingFromParentViewController || self.isBeingDismissed) &&
      [self.contentView isKindOfClass:PeachInputView.class])
    PeachCancelTouchesInView(static_cast<PeachInputView*>(self.contentView));
  if (self.changed) self.changed(@"transitionStart", YES);
  if (!transition.isInteractive || [transition viewControllerForKey:UITransitionContextFromViewControllerKey] != self) return;
  PeachDiagnosticEvent(PeachDiagnosticKind::Input, 2);
  __weak PeachRouteController* weakSelf = self;
  [transition notifyWhenInteractionChangesUsingBlock:^(id<UIViewControllerTransitionCoordinatorContext> context) {
    PeachRouteController* route = weakSelf;
    if (context.isCancelled) {
      PeachDiagnosticEvent(PeachDiagnosticKind::Input, 3);
      if (route.changed) route.changed(@"gestureCancel", YES);
    }
  }];
}
- (void)didReceiveMemoryWarning {
  [super didReceiveMemoryWarning];
  PeachDiscardDetachedRasters(self.viewIfLoaded);
}
- (void)viewDidDisappear:(BOOL)animated {
  [super viewDidDisappear:animated];
  // the route one step back keeps its text rasters, as uikit keeps a label's contents, so going back
  // never redraws them inside the transition. a removed route and the ones further back drop theirs.
  NSArray<UIViewController*>* stack = self.navigationController.viewControllers;
  const NSUInteger index = stack ? [stack indexOfObjectIdenticalTo:self] : NSNotFound;
  if (index == NSNotFound || index + 2 < stack.count) PeachDiscardDetachedRasters(self.viewIfLoaded);
  else if (index && index + 1 < stack.count) PeachDiscardDetachedRasters(stack[index - 1].viewIfLoaded);
  PeachDiagnosticRoute(PeachDiagnosticKind::TransitionOutEnd, _routeName);
  if (self.changed) self.changed(@"transitionEnd", YES);
  // custom delegates can dismiss through uikit without an adaptive presentation callback.
  if (self.modalPresentationStyle == UIModalPresentationCustom && self.isBeingDismissed && self.dismissed)
    dispatch_async(dispatch_get_main_queue(), self.dismissed);
}
// RNSScreen's setStackPresentation and updateFormSheetPresentationStyle, for the iOS 18 floor.
- (void)present:(const StackRoute&)route fromRoute:(PeachRouteController*)sourceRoute {
  NSString* presentation = PeachRecordString(route.presentation);
  const BOOL isPopover = route.presentation == "popover";
  self.adaptivePresentation = isPopover ? routePresentationStyle(route.adaptivePresentation) : nil;
  if (!self.preferredTransition)
    self.modalTransitionStyle = [self.animation isEqualToString:@"fade"] ? UIModalTransitionStyleCrossDissolve
      : [self.animation isEqualToString:@"flip"] ? UIModalTransitionStyleFlipHorizontal
      : UIModalTransitionStyleCoverVertical;
  self.modalInPresentation = !self.gestureEnabled || self.guardsRemoval;
  if (!self.presentingViewController) {
    NSNumber* style = routePresentationStyle(route.presentation);
    NSAssert(style, @"native stack presentation %@ has no UIKit style", presentation);
    self.modalPresentationStyle = static_cast<UIModalPresentationStyle>(style.integerValue);
    if (route.presentation == "modal" && !route.header.nativeDefaults)
      self.sheetPresentationController.prefersPageSizing = YES;
    self.presentationController.delegate = self;
  }
  UIPopoverPresentationController* popover = isPopover ? self.popoverPresentationController : nil;
  if (popover) {
    const peach_container::StackPopover spec = route.popover.value_or(peach_container::StackPopover{});
    NSString* identifier = PeachRecordString(spec.sourceIdentifier);
    NSString* barIdentifier = PeachRecordString(spec.sourceBarButtonItemIdentifier);
    UIView* view = identifier ? [PEACH_SWIFTUI_CLASS(PeachZoomMarker, @"PeachOneControls.PeachZoomMarker") sourceViewForIdentifier:identifier] : nil;
    UIBarButtonItem* item = barIdentifier ? routeBarItem(sourceRoute, barIdentifier) : nil;
    if (!view && !item)
      [NSException raise:NSInvalidArgumentException format:@"popover source %@ is not mounted", identifier ?: barIdentifier];
    const auto& rect = spec.sourceRect;
    CGRect sourceRect = rect ? CGRectMake(rect->x, rect->y, rect->width, rect->height) : CGRectNull;
    static NSDictionary* directions = @{
      @"up": @(UIPopoverArrowDirectionUp), @"down": @(UIPopoverArrowDirectionDown),
      @"left": @(UIPopoverArrowDirectionLeft), @"right": @(UIPopoverArrowDirectionRight),
    };
    const auto& arrows = spec.permittedArrowDirections;
    UIPopoverArrowDirection permitted = arrows ? 0 : UIPopoverArrowDirectionAny;
    for (const auto& direction : arrows.value_or(std::vector<std::string>{}))
      permitted |= [directions[PeachRecordString(direction)] unsignedIntegerValue];
    NSMutableArray<UIView*>* passthrough = [NSMutableArray array];
    for (const auto& name : spec.passthroughViewIdentifiers.value_or(std::vector<std::string>{}))
      if (UIView* target = [PEACH_SWIFTUI_CLASS(PeachZoomMarker, @"PeachOneControls.PeachZoomMarker") sourceViewForIdentifier:PeachRecordString(name)]) [passthrough addObject:target];
    [PEACH_SWIFTUI_CLASS(PeachPopoverController, @"PeachOneControls.PeachPopoverController") configurePopover:popover sourceView:view sourceItem:item
      sourceRect:sourceRect arrows:permitted passthroughViews:passthrough];
    const auto size = spec.preferredContentSize.value_or(peach_container::StackSize{});
    self.preferredContentSize = CGSizeMake(size.width, size.height);
  }
  if (!route.sheet && !self.sheetConfiguration) return;
  UISheetPresentationController* sheet = popover ? popover.adaptiveSheetPresentationController : self.sheetPresentationController;
  if (!sheet) return;
  sheet.delegate = self;
  if (!self.sheetConfiguration) self.sheetConfiguration = [PeachStackSheetConfiguration new];
  [self.sheetConfiguration configure:route.sheet sheet:sheet presented:self from:sourceRoute
    nativeDefaults:route.header.nativeDefaults defaultSize:popover ? self.preferredContentSize : CGSizeZero];
}
- (BOOL)respondsToSelector:(SEL)selector {
  if (selector == @selector(adaptivePresentationStyleForPresentationController:traitCollection:))
    return self.adaptivePresentation != nil;
  if (selector == @selector(presentationController:viewControllerForAdaptivePresentationStyle:))
    return [self.routeTransitionDelegate respondsToSelector:selector];
  return [super respondsToSelector:selector];
}
- (UIModalPresentationStyle)adaptivePresentationStyleForPresentationController:(UIPresentationController*)controller
    traitCollection:(UITraitCollection*)traits {
  return traits.horizontalSizeClass == UIUserInterfaceSizeClassCompact
    ? static_cast<UIModalPresentationStyle>(self.adaptivePresentation.integerValue)
    : UIModalPresentationNone;
}
- (UIViewController*)presentationController:(UIPresentationController*)controller
    viewControllerForAdaptivePresentationStyle:(UIModalPresentationStyle)style {
  id<UIAdaptivePresentationControllerDelegate> delegate =
    (id<UIAdaptivePresentationControllerDelegate>)self.routeTransitionDelegate;
  return [delegate presentationController:controller viewControllerForAdaptivePresentationStyle:style];
}
- (BOOL)presentationControllerShouldDismiss:(UIPresentationController*)controller {
  return self.gestureEnabled && !self.guardsRemoval;
}
- (void)presentationControllerDidAttemptToDismiss:(UIPresentationController*)controller {
  if (self.gestureEnabled && self.guardsRemoval && self.dismissRequested) self.dismissRequested();
}
- (void)presentationControllerDidDismiss:(UIPresentationController*)controller { if (self.dismissed) self.dismissed(); }
- (void)sheetPresentationControllerDidChangeSelectedDetentIdentifier:(UISheetPresentationController*)sheet {
  if (!self.detentChanged) return;
  NSUInteger index = [sheet.detents indexOfObjectPassingTest:^BOOL(UISheetPresentationControllerDetent* detent, NSUInteger, BOOL*) {
    return [detent.identifier isEqualToString:sheet.selectedDetentIdentifier];
  }];
  self.detentChanged(index == NSNotFound ? 0 : index);
}
@end

@interface PeachImmediateStackAnimator : NSObject <UIViewControllerAnimatedTransitioning>
@end

@implementation PeachImmediateStackAnimator
- (NSTimeInterval)transitionDuration:(id<UIViewControllerContextTransitioning>)context { return 0; }
- (void)animateTransition:(id<UIViewControllerContextTransitioning>)context {
  UIViewController* target = [context viewControllerForKey:UITransitionContextToViewControllerKey];
  UIView* view = [context viewForKey:UITransitionContextToViewKey];
  view.frame = [context finalFrameForViewController:target];
  [context.containerView addSubview:view];
  [context completeTransition:!context.transitionWasCancelled];
}
@end

@interface PeachGuardedBackButtonItem : UIBarButtonItem {
 @public
  std::optional<std::optional<peach_container::BarFont>> appliedTitleStyle;
}
@property(nonatomic) BOOL menuHidden;
@end
@implementation PeachGuardedBackButtonItem
- (void)setMenu:(UIMenu*)menu { [super setMenu:self.menuHidden ? nil : menu]; }
@end

@interface PeachStackAnimator : NSObject <UIViewControllerAnimatedTransitioning>
- (instancetype)initWithRoute:(PeachRouteController*)route pushing:(BOOL)pushing;
- (instancetype)initForSwipe:(PeachRouteController*)route fullScreen:(BOOL)fullScreen;
@end

@implementation PeachStackAnimator {
  NSString* _animation;
  NSTimeInterval _duration;
  BOOL _pushing;
  BOOL _gestureShadow;
}
- (instancetype)initWithRoute:(PeachRouteController*)route pushing:(BOOL)pushing {
  if ((self = [super init])) {
    _animation = route.animation;
    _duration = route.animationDuration;
    _pushing = pushing;
  }
  return self;
}
- (instancetype)initForSwipe:(PeachRouteController*)route fullScreen:(BOOL)fullScreen {
  if ((self = [self initWithRoute:route pushing:NO])) {
    if (!route.animationMatchesGesture || [route.animation isEqualToString:@"default"] || [route.animation isEqualToString:@"flip"])
      _animation = route.verticalGesture ? @"slide_from_bottom" : @"simple_push";
    if (@available(iOS 26.0, *)) _gestureShadow = NO;
    else _gestureShadow = fullScreen && route.fullScreenGestureShadowEnabled && [_animation isEqualToString:@"simple_push"];
  }
  return self;
}
- (NSTimeInterval)transitionDuration:(id<UIViewControllerContextTransitioning>)context { return _duration; }
- (void)animateTransition:(id<UIViewControllerContextTransitioning>)context {
  UIView* from = [context viewForKey:UITransitionContextFromViewKey];
  UIView* to = [context viewForKey:UITransitionContextToViewKey];
  UIViewController* target = [context viewControllerForKey:UITransitionContextToViewControllerKey];
  UIView* container = context.containerView;
  to.frame = [context finalFrameForViewController:target];
  if (_pushing) [container addSubview:to];
  else [container insertSubview:to belowSubview:from];

  const BOOL fade = [_animation isEqualToString:@"fade"];
  const BOOL fadeFromBottom = [_animation isEqualToString:@"fade_from_bottom"];
  const BOOL simplePush = [_animation isEqualToString:@"simple_push"];
  CGFloat direction = container.effectiveUserInterfaceLayoutDirection == UIUserInterfaceLayoutDirectionRightToLeft ? -1 : 1;
  CGFloat x = simplePush ? direction * container.bounds.size.width : 0;
  const CGFloat bottom = container.bounds.size.height;
  const CGFloat y = simplePush || fade ? 0 : fadeFromBottom ? 0.08 * bottom : bottom;
  UIView* animated = _pushing ? to : from;
  UIView* behind = _pushing ? from : to;
  const CGAffineTransform shift = CGAffineTransformMakeTranslation(x, y);
  const CGAffineTransform parallax = CGAffineTransformMakeTranslation(-0.3 * x, 0);
  const CGFloat opacity = fade || fadeFromBottom ? 0 : 1;
  if (_pushing) {
    animated.transform = shift;
    animated.alpha = opacity;
  } else {
    behind.transform = parallax;
  }
  if (context.isInteractive) {
    UIView* scrim = nil;
    if (_gestureShadow) {
      scrim = [[UIView alloc] initWithFrame:from.frame];
      scrim.backgroundColor = UIColor.blackColor;
      scrim.alpha = 0.1;
      [container insertSubview:scrim belowSubview:from];
    }
    [UIView animateWithDuration:_duration delay:0 options:UIViewAnimationOptionCurveLinear animations:^{
      animated.transform = shift;
      behind.transform = CGAffineTransformIdentity;
      animated.alpha = opacity;
      scrim.alpha = 0;
    } completion:^(BOOL) {
      [scrim removeFromSuperview];
      animated.transform = behind.transform = CGAffineTransformIdentity;
      animated.alpha = 1;
      [context completeTransition:!context.transitionWasCancelled];
    }];
    return;
  }
  // screens uses 0.35s as the phase reference and scales it to animationDuration.
  const NSTimeInterval slideDuration = fadeFromBottom && !_pushing ? _duration * 0.25 / 0.35 : _duration;
  UIViewAnimationCurve curve = fadeFromBottom ? (_pushing ? UIViewAnimationCurveEaseOut : UIViewAnimationCurveEaseIn)
    : UIViewAnimationCurveEaseInOut;
  UIViewPropertyAnimator* animator = simplePush
    ? [[UIViewPropertyAnimator alloc] initWithDuration:slideDuration timingParameters:[[UISpringTimingParameters alloc] initWithDampingRatio:4.56]]
    : [[UIViewPropertyAnimator alloc] initWithDuration:slideDuration curve:curve animations:nil];
  [animator addAnimations:^{
    animated.transform = self->_pushing ? CGAffineTransformIdentity : shift;
    behind.transform = self->_pushing ? parallax : CGAffineTransformIdentity;
    if (fade) animated.alpha = self->_pushing ? 1 : 0;
  }];
  [animator addCompletion:^(UIViewAnimatingPosition position) {
    animated.transform = behind.transform = CGAffineTransformIdentity;
    animated.alpha = 1;
    [context completeTransition:!context.transitionWasCancelled];
  }];
  [animator startAnimation];
  if (fadeFromBottom) {
    const NSTimeInterval fadeDuration = _duration * (_pushing ? 0.2 : 0.15) / 0.35;
    UIViewPropertyAnimator* fadeAnimator = [[UIViewPropertyAnimator alloc] initWithDuration:fadeDuration
      curve:_pushing ? UIViewAnimationCurveEaseOut : UIViewAnimationCurveLinear animations:^{
        animated.alpha = self->_pushing ? 1 : 0;
      }];
    [fadeAnimator startAnimationAfterDelay:_pushing ? 0 : _duration * 0.1 / 0.35];
  }
}
@end

@interface PeachNavigationBar : UINavigationBar
@property(nonatomic) BOOL passThroughEmptySpace;
@end

@implementation PeachNavigationBar
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
  UIView* hit = [super hitTest:point withEvent:event];
  if (!self.passThroughEmptySpace || !hit) return hit;
  if (hit == self) return nil;
  // full-width non-interactive bar containers pass empty-space touches through to scrolling
  // content beneath while keeping bar items, glass platters, and integrated search interactive.
  if (hit.bounds.size.width >= self.bounds.size.width - 1 &&
      ![hit isKindOfClass:UIControl.class] &&
      ![hit isKindOfClass:UISearchBar.class]) {
    UINavigationItem* item = self.topItem;
    if (hit != item.titleView) {
      BOOL custom = NO;
      for (UIBarButtonItem* button in item.leftBarButtonItems)
        if (button.customView == hit) custom = YES;
      for (UIBarButtonItem* button in item.rightBarButtonItems)
        if (button.customView == hit) custom = YES;
      if (!custom) return nil;
    }
  }
  return hit;
}
@end

@interface PeachNavigation () <UINavigationControllerDelegate, UIGestureRecognizerDelegate>
@end
static UISemanticContentAttribute documentDirection = UISemanticContentAttributeUnspecified;
NSNotificationName const PeachDocumentDirectionChanged = @"PeachDocumentDirectionChanged";

UISemanticContentAttribute PeachDocumentDirection(void) { return documentDirection; }

void PeachSetDocumentDirection(UIWindowScene* scene, NSString* dir) {
  const BOOL rtl = [dir isEqualToString:@"rtl"];
  const UISemanticContentAttribute next = rtl ? UISemanticContentAttributeForceRightToLeft
    : [dir isEqualToString:@"ltr"] ? UISemanticContentAttributeForceLeftToRight
    : UISemanticContentAttributeUnspecified;
  // reading an unset override raises, so check before clearing it
  if (next != UISemanticContentAttributeUnspecified)
    scene.traitOverrides.layoutDirection = rtl ? UITraitEnvironmentLayoutDirectionRightToLeft
      : UITraitEnvironmentLayoutDirectionLeftToRight;
  else if ([scene.traitOverrides containsTrait:UITraitLayoutDirection.class])
    [scene.traitOverrides removeTrait:UITraitLayoutDirection.class];
  if (next == documentDirection) return;
  documentDirection = next;
  [NSNotificationCenter.defaultCenter postNotificationName:PeachDocumentDirectionChanged object:nil];
}

@implementation PeachNavigation {
  UINavigationController* _controller;
  __weak id<PeachViewLookup> _views;
  NSMutableDictionary<NSString*, PeachRouteController*>* _routes;
  NSMutableDictionary<NSString*, PeachRouteController*>* _retiring;
  NSArray<PeachRouteController*>* _pendingStack;
  NSArray<PeachRouteController*>* _pendingModals;
  BOOL _waitingForStackTransition;
  BOOL _reportedNativePop;
  NSArray<NSString*>* _expected;
  NSMutableSet<UIView*>* _transitionViews;
  void (^_changed)(NSString*, NSString*, BOOL);
  PeachContainerEmit _emit;
  std::vector<StackRoute> _specRoutes;
  UIUserInterfaceStyle _barStyle;
  BOOL _dirty;
  NSMutableArray<PeachRouteController*>* _presented;
  NSArray<PeachRouteController*>* _modals;
  std::vector<peach_container::StackSearchCommand> _searchCommands;
  NSMutableSet<UIView*>* _dismissingViews;
  BOOL _updatingModals;
  BOOL _scheduleModals;
  BOOL _retirePending;
  UIPanGestureRecognizer* _fullSwipe;
  UIScreenEdgePanGestureRecognizer* _leftSwipe;
  UIScreenEdgePanGestureRecognizer* _rightSwipe;
  UIPercentDrivenInteractiveTransition* _swipeTransition;
  id<UIViewControllerAnimatedTransitioning> _delegateAnimator;
  id<UINavigationControllerDelegate> _animatorDelegate;
  BOOL _verticalSwipe;
  BOOL _isFullSwipe;
  peach_core* _cssCore;
}
- (instancetype)init {
  self = [super init];
  if (self) {
    _controller = [[UINavigationController alloc] initWithNavigationBarClass:PeachNavigationBar.class toolbarClass:nil];
    _controller.delegate = self;
    if (PeachDocumentDirection() != UISemanticContentAttributeUnspecified) [self followDocumentDirection];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(followDocumentDirection)
                                               name:PeachDocumentDirectionChanged object:nil];
    _routes = [NSMutableDictionary dictionary];
    _retiring = [NSMutableDictionary dictionary];
    _transitionViews = [NSMutableSet set];
    _presented = [NSMutableArray array];
    _modals = @[];
    _dismissingViews = [NSMutableSet set];
  }
  return self;
}
- (void)followDocumentDirection {
  _controller.view.semanticContentAttribute = PeachDocumentDirection();
  _controller.navigationBar.semanticContentAttribute = PeachDocumentDirection();
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readStack({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid stack record"];
  if (spec->searchCommand) {
    _searchCommands.push_back(*spec->searchCommand);
    return;
  }
  _specRoutes = std::move(spec->routes);
  _barStyle = PeachStackBarStyle(*spec);
  _emit = emit;
  _changed = ^(NSString* key, NSString* event, BOOL closing) { emit(event, @{@"key": key, @"closing": @(closing)}); };
  _dirty = YES;
}
- (BOOL)hasUnappliedPush {
  if (!_dirty || !_expected.count || !_controller.viewIfLoaded.window || _specRoutes.size() <= _expected.count)
    return NO;
  const StackRoute& route = _specRoutes.back();
  return route.presentation == "card" && ![_expected containsObject:PeachRecordString(route.key)];
}
- (void)child:(peach_node)node {}
- (BOOL)sameBarButtonArray:(NSArray<UIBarButtonItem*>*)a other:(NSArray<UIBarButtonItem*>*)b {
  if (a.count != b.count) return NO;
  for (NSUInteger i = 0; i < a.count; ++i)
    if (a[i] != b[i]) return NO;
  return YES;
}

- (NSArray<UIBarButtonItem*>*)headerItems:(const std::vector<StackHeaderItem>&)items
                                 previous:(const std::vector<StackHeaderItem>&)previousSpec
                                 existing:(NSArray<UIBarButtonItem*>*)existing
                                      key:(NSString*)key
                                     side:(NSString*)side
                                    views:(id<PeachViewLookup>)views {
  using Type = StackHeaderItem::Type;
  NSMutableArray<UIBarButtonItem*>* buttons = [NSMutableArray arrayWithCapacity:items.size()];
  const BOOL canReuse = previousSpec.size() == existing.count;
  for (size_t i = 0; i < items.size(); ++i) {
    const StackHeaderItem& item = items[i];
    if (canReuse && i < previousSpec.size() && item == previousSpec[i]) {
      UIBarButtonItem* reused = existing[i];
      if (item.type != Type::custom || reused.customView == [views viewForNode:routeNode(item.node)]) {
        [buttons addObject:reused];
        continue;
      }
    }
    const StackHeaderItem* prev = canReuse && i < previousSpec.size() ? &previousSpec[i] : nullptr;
    UIBarButtonItem* button = nil;
    if (item.type == Type::custom) {
      UIView* view = [views viewForNode:routeNode(item.node)];
      NSAssert(view, @"native header requires a mounted core view");
      const CGSize nextSize = CGSizeMake(item.width.value_or(0), item.height.value_or(0));
      if (!CGSizeEqualToSize(view.bounds.size, nextSize))
        view.bounds = CGRectMake(0, 0, nextSize.width, nextSize.height);
      if (prev && prev->type == Type::custom && existing[i].customView == view) {
        button = existing[i];
        if (@available(iOS 26.0, *)) {
          if (item.hidesSharedBackground != prev->hidesSharedBackground)
            button.hidesSharedBackground = item.hidesSharedBackground.value_or(false);
        }
      } else {
        button = [[UIBarButtonItem alloc] initWithCustomView:view];
        if (@available(iOS 26.0, *))
          button.hidesSharedBackground = item.hidesSharedBackground.value_or(false);
      }
    } else if (item.type == Type::spacing) {
      if (prev && prev->type == Type::spacing) {
        button = existing[i];
        if (item.spacing != prev->spacing) button.width = item.spacing;
      } else {
        button = [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemFixedSpace target:nil action:nil];
        button.width = item.spacing;
      }
    } else {
      __weak PeachNavigation* weakSelf = self;
      NSNumber* itemIndex = @(item.index);
      void (^fire)(NSArray*) = ^(NSArray* path) {
        PeachNavigation* owner = weakSelf;
        if (owner && owner->_emit && owner->_routes[key])
          owner->_emit(@"headerAction", @{@"key": key, @"side": side, @"index": itemIndex, @"path": path});
      };
      if (item.type == Type::picker) {
        UISegmentedControl* control = [UISegmentedControl new];
        NSUInteger index = 0;
        for (const auto& choice : item.choices) {
          const NSUInteger segment = index++;
          __weak UISegmentedControl* weakControl = control;
          UIImage* image = choice.image ? PeachRecordBarImage(*choice.image, control, ^(UIImage* loaded) {
            [weakControl setImage:loaded forSegmentAtIndex:segment];
          }) : nil;
          if (image) [control insertSegmentWithImage:image atIndex:segment animated:NO];
          else [control insertSegmentWithTitle:PeachRecordString(choice.label) atIndex:segment animated:NO];
          [control setEnabled:!choice.disabled forSegmentAtIndex:segment];
        }
        const NSInteger selected = NSInteger(item.selectedIndex.value_or(0));
        control.selectedSegmentIndex = selected;
        __weak UISegmentedControl* weakControl = control;
        [control addAction:[UIAction actionWithHandler:^(UIAction*) {
          UISegmentedControl* current = weakControl;
          if (!current) return;
          const NSInteger choice = current.selectedSegmentIndex;
          current.selectedSegmentIndex = selected;
          if (choice >= 0 && choice != selected) fire(@[@(choice)]);
        }] forControlEvents:UIControlEventValueChanged];
        [buttons addObject:[[UIBarButtonItem alloc] initWithCustomView:control]];
        continue;
      }
      const BOOL isMenu = item.type == Type::menu && item.menu;
      const BOOL prevIsMenu = prev && prev->type == Type::menu && prev->menu;
      const BOOL reuseInPlace = prev && !existing[i].customView && prev->type == item.type &&
          prev->index == item.index && isMenu == prevIsMenu &&
          prev->sharesBackground == item.sharesBackground &&
          prev->hidesSharedBackground == item.hidesSharedBackground &&
          prev->identifier == item.identifier;
      void (^applyMenu)(UIBarButtonItem*) = ^(UIBarButtonItem* target) {
        __weak UIBarButtonItem* weakMenuButton = target;
        auto menu = std::make_shared<const peach_container::MenuElement>(*item.menu);
        PeachMenuFire menuFire = ^(NSArray<NSNumber*>* path, NSString*) { fire(path); };
        // the menu rebuilds once a remote image it shows has decoded
        NSObject* waiter = [NSObject new];
        __block void (^rebuild)(UIImage*) = ^(UIImage*) {
          if (UIBarButtonItem* current = weakMenuButton)
            current.menu = static_cast<UIMenu*>(PeachRecordMenuElement(*menu, @[], menuFire,
              ^UIImage*(const peach_container::BarImage& image) { return PeachRecordBarImage(image, nil, nil); }, NO));
        };
        target.menu = static_cast<UIMenu*>(PeachRecordMenuElement(*menu, @[], menuFire,
          ^UIImage*(const peach_container::BarImage& image) { return PeachRecordBarImage(image, waiter, rebuild); }, NO));
      };
      if (reuseInPlace) {
        button = existing[i];
        if (item.label != prev->label) {
          NSString* label = PeachRecordString(item.label);
          if (button.primaryAction) button.primaryAction.title = label ?: @"";
          button.title = label;
        }
        if (isMenu && item.menu != prev->menu) applyMenu(button);
      } else if (isMenu) {
        button = [[UIBarButtonItem alloc] initWithTitle:PeachRecordString(item.label) image:nil target:nil action:nil menu:nil];
        applyMenu(button);
      } else {
        UIAction* action = [UIAction actionWithHandler:^(UIAction*) { fire(@[]); }];
        action.title = PeachRecordString(item.label);
        button = [[UIBarButtonItem alloc] initWithPrimaryAction:action];
      }
      __weak UIBarButtonItem* weakButton = button;
      if (!reuseInPlace || item.image != prev->image) {
        button.image = item.image
          ? PeachRecordBarImage(*item.image, button, ^(UIImage* image) { weakButton.image = image; })
          : nil;
      }
      if (!reuseInPlace || item.disabled != prev->disabled) button.enabled = !item.disabled;
      if (!reuseInPlace || item.selected != prev->selected) button.selected = item.selected.value_or(false);
      if (!reuseInPlace || item.variant != prev->variant) {
        UIBarButtonItemStyle style = item.variant == "done" ? UIBarButtonItemStyleDone : UIBarButtonItemStylePlain;
        if (@available(iOS 26.0, *))
          if (item.variant == "prominent") style = UIBarButtonItemStyleProminent;
        button.style = style;
      }
      if (!reuseInPlace || item.width != prev->width) {
        if (item.width) button.width = *item.width;
        else if (reuseInPlace) button.width = 0;
      }
      if (!reuseInPlace || item.tintColor != prev->tintColor)
        button.tintColor = item.tintColor ? PeachRecordColor(item.tintColor) : nil;
      if (!reuseInPlace || item.labelStyle != prev->labelStyle)
        [button setTitleTextAttributes:item.labelStyle
            ? PeachBarTitleAttributes(*item.labelStyle, 17, UIFontWeightRegular) : nil
          forState:UIControlStateNormal];
      if (!reuseInPlace || item.accessibilityLabel != prev->accessibilityLabel)
        button.accessibilityLabel = PeachRecordString(item.accessibilityLabel);
      if (!reuseInPlace || item.accessibilityHint != prev->accessibilityHint)
        button.accessibilityHint = PeachRecordString(item.accessibilityHint);
      if (!reuseInPlace || item.changesSelectionAsPrimaryAction != prev->changesSelectionAsPrimaryAction) {
        if (item.changesSelectionAsPrimaryAction)
          button.changesSelectionAsPrimaryAction = *item.changesSelectionAsPrimaryAction;
        else if (reuseInPlace) button.changesSelectionAsPrimaryAction = NO;
      }
      if (@available(iOS 26.0, *)) {
        if (!reuseInPlace || item.badge != prev->badge) {
          if (const auto& badge = item.badge) {
            UIBarButtonItemBadge* value = [UIBarButtonItemBadge badgeWithString:PeachRecordString(badge->value) ?: @""];
            value.foregroundColor = PeachRecordColor(badge->foreground);
            value.backgroundColor = PeachRecordColor(badge->background);
            if (badge->font.any()) {
              const CGFloat size = badge->font.size.value_or(UIFont.smallSystemFontSize);
              const UIFontWeight weight = badge->font.weight ? PeachFontWeight(unsigned(*badge->font.weight)) : UIFontWeightRegular;
              value.font = PeachResolveBarFont(PeachRecordString(badge->font.family), size, weight);
            }
            button.badge = value;
          } else if (reuseInPlace) {
            button.badge = nil;
          }
        }
        if (!reuseInPlace) {
          if (item.sharesBackground) button.sharesBackground = *item.sharesBackground;
          if (item.hidesSharedBackground) button.hidesSharedBackground = *item.hidesSharedBackground;
          if (item.identifier) button.identifier = PeachRecordString(item.identifier);
        }
      }
    }
    [buttons addObject:button];
  }
  return buttons;
}
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  _views = views;
  if (!_controller.parentViewController) {
    UIViewController* parent = PeachContainingController(container);
    NSAssert(parent, @"navigation requires a containing view controller");
    PeachAttachController(parent, _controller, container, false);
    _controller.interactivePopGestureRecognizer.delegate = self;
    if (@available(iOS 26.0, *)) {
      UIGestureRecognizer* contentPop = _controller.interactiveContentPopGestureRecognizer;
      contentPop.delegate = self;
      [contentPop addTarget:self action:@selector(contentPopChanged:)];
    }
    if (!_fullSwipe) {
      _fullSwipe = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(handleSwipe:)];
      _leftSwipe = [[UIScreenEdgePanGestureRecognizer alloc] initWithTarget:self action:@selector(handleSwipe:)];
      _leftSwipe.edges = UIRectEdgeLeft;
      _rightSwipe = [[UIScreenEdgePanGestureRecognizer alloc] initWithTarget:self action:@selector(handleSwipe:)];
      _rightSwipe.edges = UIRectEdgeRight;
      for (UIPanGestureRecognizer* gesture in @[_fullSwipe, _leftSwipe, _rightSwipe]) {
        gesture.delegate = self;
        gesture.enabled = NO;
        [_controller.view addGestureRecognizer:gesture];
      }
    }
  }
  if (!CGRectEqualToRect(_controller.view.frame, container.bounds)) _controller.view.frame = container.bounds;
  if (!_dirty) {
    // a presentation waits for the stack's window, as RNSScreenStack's does
    if (![_presented isEqualToArray:_modals]) [self presentModals:_modals];
    return;
  }
  _dirty = NO;
  const std::vector<StackRoute> routes = _specRoutes;
  NSMutableArray<PeachRouteController*>* controllers = [NSMutableArray array];
  NSMutableArray<PeachRouteController*>* modals = [NSMutableArray array];
  NSMutableArray<NSString*>* keys = [NSMutableArray array];
  NSMutableDictionary<NSString*, PeachRouteController*>* retained = [NSMutableDictionary dictionary];
  BOOL guardedBackHistory = NO;
  for (const StackRoute& route : routes) {
    NSString* key = PeachRecordString(route.key);
    PeachRouteController* controller = _routes[key] ?: _retiring[key];
    [_retiring removeObjectForKey:key];
    if (!controller) {
      controller = [PeachRouteController new];
      controller.routeKey = key;
      const auto node = routeNode(route.node);
      controller->routeNode = node;
      controller->cssCore = _cssCore;
      controller.contentView = PeachTakeControllerView(views, node);
      if (route.presentation != "card" && !route.headerHidden) {
        controller.contentController = [UIViewController new];
        controller.contentController.view = controller.contentView;
        controller.contentController.edgesForExtendedLayout = UIRectEdgeAll;
        controller.contentController.extendedLayoutIncludesOpaqueBars = YES;
        UINavigationController* modalNav =
          [[UINavigationController alloc] initWithNavigationBarClass:PeachNavigationBar.class toolbarClass:nil];
        modalNav.viewControllers = @[controller.contentController];
        controller.modalNavigation = modalNav;
        controller.view = [UIView new];
        [controller addChildViewController:controller.modalNavigation];
        controller.modalNavigation.view.frame = controller.view.bounds;
        controller.modalNavigation.view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        [controller.view addSubview:controller.modalNavigation.view];
        [controller.modalNavigation didMoveToParentViewController:controller];
      } else controller.view = controller.contentView;
      controller.edgesForExtendedLayout = UIRectEdgeAll;
      controller.extendedLayoutIncludesOpaqueBars = YES;
    }
    controller->routeNode = routeNode(route.node);
    controller->cssCore = _cssCore;
    controller.routeName = PeachRecordString(route.name);
    NSString* delegateName = PeachRecordString(route.transitioningDelegate);
    if (delegateName != controller.transitionDelegateName && ![delegateName isEqualToString:controller.transitionDelegateName]) {
      NSObject* delegate = delegateName ? [OneNavigationTransitions makeDelegate:delegateName] : nil;
      if (delegateName) {
        Protocol* contract = route.presentation == "custom" ? @protocol(UIViewControllerTransitioningDelegate)
          : route.presentation == "popover" ? @protocol(UIAdaptivePresentationControllerDelegate)
          : @protocol(UINavigationControllerDelegate);
        if (![delegate conformsToProtocol:contract])
          [NSException raise:NSInvalidArgumentException format:@"transition delegate %@ must implement %@", delegateName, NSStringFromProtocol(contract)];
      }
      controller.transitionDelegateName = delegateName;
      controller.routeTransitionDelegate = delegate;
      controller.transitioningDelegate = route.presentation == "custom"
        ? (id<UIViewControllerTransitioningDelegate>)delegate : nil;
    }
    NSString* routeTitle = PeachRecordString(route.title);
    if (!PeachSameNavigationValue(controller.title, routeTitle)) controller.title = routeTitle;
    if (controller.contentController && !PeachSameNavigationValue(controller.contentController.title, routeTitle))
      controller.contentController.title = routeTitle;
    controller.gestureEnabled = route.gestureEnabled;
    controller.hidesBottomBarWhenPushed = route.hidesBottomBarWhenPushed.value_or(false);
    controller.keyboardHandlingEnabled = route.keyboardHandlingEnabled.value_or(false);
    controller.fullScreenGestureEnabled =
      route.fullScreenGestureEnabled ? @(*route.fullScreenGestureEnabled) : nil;
    controller.verticalGesture = route.verticalGesture;
    controller.fullScreenGestureShadowEnabled = route.fullScreenGestureShadowEnabled;
    controller.animationMatchesGesture = route.animationMatchesGesture.value_or(false);
    controller->gestureResponseDistance = route.gestureResponseDistance;
    // PeachApplyScrollEdgeEffects takes the edges by name
    NSMutableDictionary* edgeEffects = nil;
    if (route.scrollEdgeEffects) {
      edgeEffects = [NSMutableDictionary dictionary];
      const auto& edges = *route.scrollEdgeEffects;
      for (const auto& [name, effect] : {std::pair(@"top", &edges.top), std::pair(@"bottom", &edges.bottom),
             std::pair(@"left", &edges.left), std::pair(@"right", &edges.right)})
        if (NSString* value = PeachRecordString(*effect)) edgeEffects[name] = value;
    }
    if (![controller.scrollEdgeEffects isEqual:edgeEffects]) {
      controller.scrollEdgeEffects = edgeEffects;
      [controller updateScrollEdgeEffects];
    }
    controller.guardsRemoval = route.guardsRemoval.value_or(false);
    if (controller->windowTraits != route.windowTraits || !controller.windowTraitsApplied) {
      countRouteOverrides(controller->windowTraits, -1);
      countRouteOverrides(route.windowTraits, 1);
      controller->windowTraits = route.windowTraits;
      controller.windowTraitsApplied = YES;
      if (controller == _controller.topViewController || controller == _presented.lastObject)
        PeachUpdateRouteWindowTraits(controller, YES);
    }
    UINavigationItem* item = controller.contentController ? controller.contentController.navigationItem : controller.navigationItem;
    const auto& titleView = route.header.titleView;
    UIView* title = titleView ? [views viewForNode:routeNode(titleView->node)] : nil;
    if (title) {
      CGSize size = CGSizeMake(titleView->width.value_or(0), titleView->height.value_or(0));
      if (!CGSizeEqualToSize(title.bounds.size, size)) {
        title.bounds = CGRectMake(0, 0, size.width, size.height);
        [title.superview setNeedsLayout];
      }
    }
    if (item.titleView != title) item.titleView = title;
    if (@available(iOS 26.0, *)) {
      NSString* subtitle = PeachRecordString(route.subtitle);
      if (!PeachSameNavigationValue(item.subtitle, subtitle)) item.subtitle = subtitle;
    }
    const auto& zoom = route.zoom;
    NSString* barIdentifier = zoom ? PeachRecordString(zoom->sourceBarButtonItemIdentifier) : nil;
    NSString* zoomIdentifier = zoom ? PeachRecordString(zoom->zoomTransitionSourceIdentifier) : nil;
    if (@available(iOS 26.0, *)) zoomIdentifier = barIdentifier ?: zoomIdentifier;
    if (controller.zoom && (![controller.zoom.identifier isEqualToString:zoomIdentifier] ||
        controller.zoom.usesBarButtonItem != (barIdentifier != nil))) {
      [controller.zoom detach];
      controller.zoom = nil;
    }
    if (zoomIdentifier.length) {
      if (!controller.zoom) {
        UIBarButtonItem* (^barButton)(UIViewController*) = nil;
        if (@available(iOS 26.0, *)) {
          __weak PeachRouteController* modalSource = route.presentation == "card"
            ? nil : (modals.lastObject ?: controllers.lastObject);
          if (barIdentifier) barButton = ^UIBarButtonItem*(UIViewController* source) {
            // uikit may give full-screen presentations the window's root as their source.
            return routeBarItem(modalSource ?: source, barIdentifier);
          };
        }
        controller.zoom = [[PEACH_SWIFTUI_CLASS(PeachZoomTransition, @"PeachOneControls.PeachZoomTransition") alloc] initWithController:controller
          identifier:zoomIdentifier barButtonItem:barButton];
      }
      CGFloat (^alignmentYOffset)(void) = nil;
      if (route.headerInsetsContent && [controller.contentView isKindOfClass:PeachSafeAreaView.class]) {
        __weak PeachSafeAreaView* content = static_cast<PeachSafeAreaView*>(controller.contentView);
        alignmentYOffset = ^CGFloat { return content.unpublishedTopInset; };
      }
      const auto& bounds = zoom->dismissalBoundsRect;
      const auto bound = [&](std::optional<double> peach_container::StackZoomBounds::*edge) -> NSNumber* {
        return bounds && (*bounds).*edge ? @(*((*bounds).*edge)) : nil;
      };
      using Bounds = peach_container::StackZoomBounds;
      [controller.zoom configureWithMinX:bound(&Bounds::minX) maxX:bound(&Bounds::maxX) minY:bound(&Bounds::minY)
        maxY:bound(&Bounds::maxY)
        gestureEnabled:controller.gestureEnabled && !controller.guardsRemoval
        alignmentYOffset:alignmentYOffset];
    }
    NSString* preset = PeachRecordString(route.preferredTransition);
    if (controller.zoom) controller.transitionPreset = nil;
    else if (controller.transitionPreset != preset && ![controller.transitionPreset isEqualToString:preset]) {
      controller.transitionPreset = preset;
      if ([preset isEqualToString:@"coverVertical"])
        controller.preferredTransition = [UIViewControllerTransition coverVerticalTransition];
      else if ([preset isEqualToString:@"flipHorizontal"])
        controller.preferredTransition = [UIViewControllerTransition flipHorizontalTransition];
      else if ([preset isEqualToString:@"crossDissolve"])
        controller.preferredTransition = [UIViewControllerTransition crossDissolveTransition];
      else if ([preset isEqualToString:@"partialCurl"])
        controller.preferredTransition = [UIViewControllerTransition partialCurlTransition];
      else controller.preferredTransition = nil;
    }
    controller.headerHidden = route.headerHidden;
    const StackHeader& header = route.header;
    const UINavigationItemStyle style = header.navigationItemStyle == "browser" ? UINavigationItemStyleBrowser :
      header.navigationItemStyle == "editor" ? UINavigationItemStyleEditor : UINavigationItemStyleNavigator;
    if (item.style != style) item.style = style;
    PeachApplyBackVisibility(item, header);
    const BOOL largeTitle = header.largeTitleEnabled.value_or(false);
    if (largeTitle) {
      UINavigationBar* bar = (controller.modalNavigation ?: _controller).navigationBar;
      if (!bar.prefersLargeTitles) bar.prefersLargeTitles = YES;
    }
    const UINavigationItemLargeTitleDisplayMode largeTitleDisplay = largeTitle ? UINavigationItemLargeTitleDisplayModeAlways
      : header.largeTitleEnabled ? UINavigationItemLargeTitleDisplayModeNever
      : UINavigationItemLargeTitleDisplayModeAutomatic;
    if (item.largeTitleDisplayMode != largeTitleDisplay) item.largeTitleDisplayMode = largeTitleDisplay;
    const bool fresh = !controller.headerApplied;
    if (fresh || controller->header.leftItems != header.leftItems) {
      UIViewController* column = controllers.count || modals.count ? nil : _controller.parentViewController;
      UIBarButtonItem* toggle = [column conformsToProtocol:@protocol(PeachSplitColumn)]
        ? static_cast<UIViewController<PeachSplitColumn>*>(column).sidebarToggle : nil;
      NSArray<UIBarButtonItem*>* existingLeft = item.leftBarButtonItems;
      if (toggle && existingLeft.firstObject == toggle)
        existingLeft = [existingLeft subarrayWithRange:NSMakeRange(1, existingLeft.count - 1)];
      NSArray<UIBarButtonItem*>* nextLeft = [self headerItems:header.leftItems
                                                     previous:controller->header.leftItems
                                                     existing:existingLeft
                                                          key:key side:@"left" views:views];
      if (fresh || ![self sameBarButtonArray:existingLeft other:nextLeft])
        item.leftBarButtonItems = toggle ? [@[toggle] arrayByAddingObjectsFromArray:nextLeft] : nextLeft;
    }
    if (fresh || controller->header.rightItems != header.rightItems) {
      NSArray<UIBarButtonItem*>* existingRight = item.rightBarButtonItems;
      NSArray<UIBarButtonItem*>* nextRight = [self headerItems:header.rightItems
                                                      previous:controller->header.rightItems
                                                      existing:existingRight
                                                           key:key side:@"right" views:views];
      if (fresh || ![self sameBarButtonArray:existingRight other:nextRight])
        item.rightBarButtonItems = nextRight;
    }
    if (fresh || controller->header != header || controller->colors != route.colors) ++controller->headerRevision;
    controller->header = header;
    controller->colors = route.colors;
    controller.headerApplied = YES;
    if (const auto& search = route.searchBar) {
      PeachHeaderSearch* bar = controller.search ?: [PeachHeaderSearch new];
      __weak PeachNavigation* weakNavigation = self;
      bar.emit = ^(NSString* event, NSString* text) {
        PeachNavigation* owner = weakNavigation;
        if (owner && owner->_emit && owner->_routes[key])
          owner->_emit(@"search", @{@"key": key, @"event": event, @"text": text});
      };
      [bar configure:*search inItem:item];
      controller.search = bar;
    } else if (controller.search) {
      item.searchController = nil;
      controller.search = nil;
    }
    controller.animation = PeachRecordString(route.animation);
    controller.replaceWithPop = route.replaceWithPop;
    controller.skipAnimation = route.animation == "none";
    const auto duration = route.animationDuration;
    controller.animationDuration = duration && *duration >= 0 ? *duration / 1000.0 : 0.5;
    __weak PeachNavigation* weakSelf = self;
    controller.changed = ^(NSString* event, BOOL closing) {
      PeachNavigation* owner = weakSelf;
      if (owner && owner->_changed) owner->_changed(key, event, closing);
    };
    NSString* below = keys.lastObject;
    controller.dismissRequested = ^{
      PeachNavigation* owner = weakSelf;
      if (owner && owner->_emit && below)
        owner->_emit(@"dismissRequested", @{@"key": below, @"source": key});
    };
    controller.dismissed = ^{
      PeachNavigation* owner = weakSelf;
      if (!owner) return;
      PeachRouteController* route = owner->_routes[key];
      if (!route || ![owner->_presented containsObject:route] || [owner->_dismissingViews containsObject:route.view]) return;
      [owner->_presented removeObject:route];
      owner->_updatingModals = NO;
      if (owner->_changed && below) owner->_changed(below, @"dismissed", YES);
    };
    controller.detentChanged = ^(NSInteger index) {
      PeachNavigation* owner = weakSelf;
      if (owner && owner->_emit) owner->_emit(@"sheetDetentChange", @{@"key": key, @"index": @(index)});
    };
    if (controllers.count && route.presentation != "card") {
      [controller present:route fromRoute:modals.lastObject ?: controllers.lastObject];
      if (controller.modalNavigation) [self showHeader:controller animated:NO];
      [modals addObject:controller];
    } else {
      UINavigationItem* previous = controllers.lastObject.navigationItem;
      if (previous) guardedBackHistory |= controller.guardsRemoval;
      const BOOL replaceBackAction = previous && guardedBackHistory;
      if (replaceBackAction && !item.backAction) {
        __weak PeachRouteController* weakRoute = controller;
        item.backAction = [UIAction actionWithHandler:^(UIAction*) {
          PeachRouteController* route = weakRoute;
          if (route.dismissRequested) route.dismissRequested();
        }];
      } else if (!replaceBackAction && item.backAction) item.backAction = nil;
      PeachApplyBackTitle(previous, controller->header);
      const BOOL hideMenu = replaceBackAction || !controller->header.backMenuEnabled;
      const auto& backFont = controller->header.backTitleStyle;
      const bool backStyled = backFont && (backFont->fontFamily || backFont->fontSize);
      if (hideMenu || backStyled) {
        NSString* title = previous.backButtonDisplayMode == UINavigationItemBackButtonDisplayModeDefault
          ? previous.backButtonTitle ?: previous.title : nil;
        if (!previous.backBarButtonItem) {
          previous.backBarButtonItem = [[PeachGuardedBackButtonItem alloc] initWithTitle:title
            style:UIBarButtonItemStylePlain target:nil action:nil];
        } else if (!PeachSameNavigationValue(previous.backBarButtonItem.title, title)) {
          previous.backBarButtonItem.title = title;
        }
        PeachGuardedBackButtonItem* button = static_cast<PeachGuardedBackButtonItem*>(previous.backBarButtonItem);
        button.menuHidden = hideMenu;
        if (hideMenu && button.menu) button.menu = nil;
        const std::optional<peach_container::BarFont> normalizedBackStyle = backStyled
          ? std::optional(peach_container::BarFont{backFont->fontFamily, backFont->fontSize, std::nullopt})
          : std::nullopt;
        if (button->appliedTitleStyle != normalizedBackStyle) {
          button->appliedTitleStyle = normalizedBackStyle;
          [button setTitleTextAttributes:normalizedBackStyle
              ? PeachBarTitleAttributes(peach_container::BarTextStyle{{}, *normalizedBackStyle}, 17, UIFontWeightRegular) : nil
            forState:UIControlStateNormal];
        }
      } else if (previous.backBarButtonItem) {
        previous.backBarButtonItem = nil;
      }
      [controllers addObject:controller];
    }
    [keys addObject:key];
    retained[key] = controller;
  }
  for (NSString* key in _routes)
    if (!retained[key]) _retiring[key] = _routes[key];
  _routes = retained;
  NSArray<UIViewController*>* current = _controller.viewControllers;
  NSArray<NSString*>* stackKeys = [controllers valueForKey:@"routeKey"];
  // a render during an in-flight interactive pop still carries the pre-pop routes;
  // queueing _pendingStack here would suppress dismissed and re-push the popped route.
  if (_controller.transitionCoordinator && current.count < _expected.count &&
      [stackKeys isEqualToArray:_expected] && [_modals isEqualToArray:modals]) {
    _pendingStack = nil;
    _pendingModals = nil;
  } else if (current.count && controllers.count &&
      (current.lastObject != controllers.lastObject ||
       (_controller.transitionCoordinator &&
        (![current isEqualToArray:controllers] || ![_modals isEqualToArray:modals])))) {
    // uikit starts top-controller transitions outside the core's disabled-actions transaction.
    _pendingStack = controllers;
    _pendingModals = modals;
  } else {
    _pendingStack = nil;
    _pendingModals = nil;
    [self applyStack:controllers modals:modals animate:YES];
  }
}
- (void)applyPendingStack {
  [self applyPendingStackAnimated:YES];
}
- (void)applyPendingStackAnimated:(BOOL)animate {
  if (!_pendingStack) {
    [self performSearchCommands];
    return;
  }
  id<UIViewControllerTransitionCoordinator> transition = _controller.transitionCoordinator;
  if (transition) {
    if (_waitingForStackTransition) return;
    __weak PeachNavigation* weakSelf = self;
    _waitingForStackTransition = [transition animateAlongsideTransition:nil
      completion:^(id<UIViewControllerTransitionCoordinatorContext>) {
        dispatch_async(dispatch_get_main_queue(), ^{
          PeachNavigation* owner = weakSelf;
          if (!owner) return;
          owner->_waitingForStackTransition = NO;
          [owner applyPendingStack];
        });
      }];
    if (_waitingForStackTransition) return;
  }
  NSArray<PeachRouteController*>* stack = _pendingStack;
  NSArray<PeachRouteController*>* modals = _pendingModals;
  _pendingStack = nil;
  _pendingModals = nil;
  [self applyStack:stack modals:modals animate:animate];
  [self performSearchCommands];
}
- (BOOL)hasPendingStackTransition {
  return _pendingStack.lastObject && _pendingStack.lastObject != _controller.topViewController;
}
- (void)performSearchCommands {
  for (const auto& command : _searchCommands) [_routes[PeachRecordString(command.key)].search perform:command];
  _searchCommands.clear();
}
- (void)applyStack:(NSArray<PeachRouteController*>*)controllers modals:(NSArray<PeachRouteController*>*)modals
           animate:(BOOL)animate {
  _expected = [controllers valueForKey:@"routeKey"];
  BOOL initialAttach = NO;
  BOOL animated = NO;
  if (![_controller.viewControllers isEqualToArray:controllers]) {
    NSArray<UIViewController*>* previous = _controller.viewControllers;
    PeachRouteController* next = controllers.lastObject;
    // when the top controller is unchanged (e.g. clearHistory pruning buried routes),
    // uikit performs no transition and never calls didShowViewController: to clear
    // _transitionViews, which would strand pruned routes in _retiring forever.
    const BOOL topChanged = previous.lastObject != next;
    if (topChanged) {
      for (UIViewController* controller in previous) [_transitionViews addObject:controller.view];
    }
    PeachRouteController* transition = [previous containsObject:next]
      ? static_cast<PeachRouteController*>(previous.lastObject)
      : next;
    animated = topChanged && animate && previous.count > 0 && !transition.skipAnimation;
    initialAttach = !animated && previous.count == 0 && controllers.count > 0;
    if (initialAttach && next.headerHidden && !_controller.navigationBarHidden)
      [_controller setNavigationBarHidden:YES animated:NO];
    PeachRouteController* outgoing = static_cast<PeachRouteController*>(previous.lastObject);
    if (topChanged) {
      PeachReleaseParkedTableRowsInView(outgoing.viewIfLoaded);
      PeachReleaseParkedTableRowsInView(next.viewIfLoaded);
    }
    if (animated) {
      id tabs = _controller.tabBarController.delegate;
      if ([tabs isKindOfClass:PeachTabs.class])
        [static_cast<PeachTabs*>(tabs) prepareStack:_controller controllers:controllers];
    }
    if (animated && next.replaceWithPop && ![previous containsObject:next] && ![controllers containsObject:outgoing]) {
      if (previous.count == 1 && controllers.count == 1) outgoing.navigationItem.hidesBackButton = YES;
      [_controller setViewControllers:[controllers arrayByAddingObject:outgoing] animated:NO];
      [_controller popViewControllerAnimated:YES];
    } else [_controller setViewControllers:controllers animated:animated];
  }
  if (!animated || !_controller.transitionCoordinator) [self showHeader:controllers.lastObject animated:NO];
  else [self syncGestureRecognizersForRoute:controllers.lastObject navigation:_controller];
  if (initialAttach && _controller.viewIfLoaded.window) {
    // attach the initial root view into the window now so safe-area observers settle before commit.
    PeachDisableActionsScope noActions;
    [_controller.view setNeedsLayout];
    [_controller.view layoutIfNeeded];
  }
  _modals = modals;
  [self presentModals:modals];
  [self scheduleRetireRoutes:40];
}
- (void)scheduleRetireRoutes:(NSUInteger)remainingAttempts {
  if (!_retiring.count) return;
  if (remainingAttempts > 0) {
    const PeachInteractionState interaction = PeachDiagnosticsInteraction(CACurrentMediaTime());
    if (interaction.touching || interaction.scrolling) {
      if (_retirePending) return;
      _retirePending = YES;
      __weak PeachNavigation* weakSelf = self;
      dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 150 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        PeachNavigation* owner = weakSelf;
        if (!owner) return;
        owner->_retirePending = NO;
        [owner scheduleRetireRoutes:remainingAttempts - 1];
      });
      return;
    }
  }
  [self retireRoutes];
}
- (void)retireRoutes {
  for (NSString* key in _retiring.allKeys) {
    PeachRouteController* route = _retiring[key];
    if ([_controller.viewControllers containsObject:route] || [_transitionViews containsObject:route.view] ||
        [_presented containsObject:route] || [_dismissingViews containsObject:route.view]) continue;
    [_retiring removeObjectForKey:key];
    if (_emit) _emit(@"retired", @{@"key": key});
  }
}
// RNSScreenStack's setModalViewControllers: keep the common prefix, dismiss above it, present the rest in a chain.
- (void)presentModals:(NSArray<PeachRouteController*>*)controllers {
  if (_updatingModals) {
    _scheduleModals = YES;
    return;
  }
  if ([_presented isEqualToArray:controllers] ||
      (!_controller.viewIfLoaded.window && !_presented.lastObject.viewIfLoaded.window)) return;
  _updatingModals = YES;
  UIViewController* root = _controller;
  NSUInteger rootIndex = 0;
  for (NSUInteger index = 0; index < MIN(_presented.count, controllers.count) && _presented[index] == controllers[index]; ++index) {
    root = controllers[index];
    rootIndex = index + 1;
  }
  for (NSUInteger index = rootIndex; index < controllers.count; ++index)
    NSAssert(![_presented containsObject:controllers[index]], @"presented routes cannot be reordered");
  __weak PeachNavigation* weakSelf = self;
  void (^after)(void) = ^{
    PeachNavigation* owner = weakSelf;
    if (!owner) return;
    owner->_updatingModals = NO;
    [owner->_dismissingViews removeAllObjects];
    [owner scheduleRetireRoutes:40];
    if (owner->_scheduleModals) {
      owner->_scheduleModals = NO;
      [owner presentModals:owner->_modals];
    }
  };
  void (^finish)(void) = ^{
    PeachNavigation* owner = weakSelf;
    if (!owner) return;
    if (rootIndex < owner->_presented.count)
      [owner->_presented removeObjectsInRange:NSMakeRange(rootIndex, owner->_presented.count - rootIndex)];
    if (rootIndex >= controllers.count) return after();
    UIViewController* previous = root;
    for (NSUInteger index = rootIndex; index < controllers.count; ++index) {
      PeachRouteController* next = controllers[index];
      if (next.sheetConfiguration.needsContentMeasurement) return after();
      const BOOL last = index == controllers.count - 1;
      // a presented screen takes its scheme from the window, past any controller that set one
      UIViewController* scheme = owner->_controller;
      while (scheme.overrideUserInterfaceStyle == UIUserInterfaceStyleUnspecified && scheme.parentViewController)
        scheme = scheme.parentViewController;
      next.overrideUserInterfaceStyle = scheme.overrideUserInterfaceStyle;
      if (previous.beingDismissed) return after();
      PeachReleaseParkedTableRowsInView(previous.viewIfLoaded);
      [previous presentViewController:next animated:last && !next.skipAnimation completion:^{
        PeachNavigation* current = weakSelf;
        if (!current) return;
        [current->_presented addObject:next];
        if (last) after();
      }];
      previous = next;
    }
  };
  PeachRouteController* first = rootIndex < _presented.count ? _presented[rootIndex] : nil;
  UIViewController* presenter = first.presentingViewController;
  if (presenter) {
    for (NSUInteger index = rootIndex; index < _presented.count; ++index) [_dismissingViews addObject:_presented[index].view];
    if (![first isBeingDismissed]) {
      [presenter dismissViewControllerAnimated:!first.skipAnimation completion:finish];
    }
    else [[first transitionCoordinator] animateAlongsideTransition:nil completion:^(id<UIViewControllerTransitionCoordinatorContext>) { finish(); }];
    return;
  }
  finish();
}
- (id)nativeHandleObject { return _controller.parentViewController ? _controller : nil; }
- (NSDictionary<NSString*, id>*)nativeHandlesForView:(UIView*)view {
  for (PeachRouteController* route in [_routes.allValues arrayByAddingObjectsFromArray:_retiring.allValues]) {
    if (route.contentView != view) continue;
    UINavigationController* navigation = route.modalNavigation ?: route.navigationController;
    if (!navigation) return nil;
    NSMutableDictionary<NSString*, id>* handles = [NSMutableDictionary dictionary];
    handles[@"viewController"] = route.contentController ?: route;
    handles[@"navigationController"] = navigation;
    if (route.presentingViewController) handles[@"presentationController"] = route.sheetPresentationController;
    return handles;
  }
  return nil;
}
- (BOOL)ownsView:(UIView*)view {
  for (PeachRouteController* route in [_routes.allValues arrayByAddingObjectsFromArray:_retiring.allValues]) {
    if (route.contentView == view) return YES;
    UINavigationItem* navigationItem = (route.contentController ?: route).navigationItem;
    if (navigationItem.titleView == view) return YES;
    for (UIBarButtonItem* item in [(navigationItem.leftBarButtonItems ?: @[]) arrayByAddingObjectsFromArray:navigationItem.rightBarButtonItems ?: @[]])
      if (item.customView == view) return YES;
  }
  if ([_transitionViews containsObject:view] || [_dismissingViews containsObject:view]) return YES;
  for (PeachRouteController* controller in _presented)
    if (controller.view == view || controller.contentView == view) return YES;
  for (PeachRouteController* controller in _controller.viewControllers)
    if (controller.view == view) return YES;
  for (PeachRouteController* controller in _pendingStack)
    if (controller.view == view) return YES;
  return NO;
}
static const char kPeachAppliedHeaderAppearanceKey = 0;
static const char kPeachAppliedBarTintKey = 0;

static void applyHeaderAppearance(PeachRouteController* route, UINavigationItem* item,
                                  UINavigationController* navigation, UIUserInterfaceStyle barStyle) {
  UINavigationBar* bar = navigation.navigationBar;
  // UINavigationBar.tintColor never returns nil; track authored tint to skip redundant tree walks.
  UIColor* nextTint = PeachRecordColor(route->colors.tint);
  id appliedTint = objc_getAssociatedObject(bar, &kPeachAppliedBarTintKey);
  id desiredTint = nextTint ?: (id)NSNull.null;
  if (appliedTint ? !PeachSameNavigationValue(appliedTint, desiredTint) : nextTint != nil) {
    bar.tintColor = nextTint;
    objc_setAssociatedObject(bar, &kPeachAppliedBarTintKey, desiredTint, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  const StackHeader header = PeachResolveStackHeader(route->cssCore, route->routeNode, route->header);
  const BOOL nativeDefaults = header.nativeDefaults;
  if (bar.overrideUserInterfaceStyle != barStyle) bar.overrideUserInterfaceStyle = barStyle;
  if ([bar isKindOfClass:PeachNavigationBar.class]) {
    const BOOL hasBackground = route->colors.backgroundExplicit;
    const BOOL transparent = header.transparent.value_or(false) ||
      (!nativeDefaults && !hasBackground && route.modalPresentationStyle == UIModalPresentationFormSheet);
    static_cast<PeachNavigationBar*>(bar).passThroughEmptySpace =
      transparent && !hasBackground && (!header.blurEffect || header.blurEffect->empty());
  }
  id cacheOwner = nativeDefaults ? (id)bar : (id)item;
  id otherOwner = nativeDefaults ? (id)item : (id)bar;
  NSArray* applied = objc_getAssociatedObject(cacheOwner, &kPeachAppliedHeaderAppearanceKey);
  NSArray* nextKey = @[
    @(nativeDefaults),
    @((unsigned long long)(uintptr_t)route),
    @(route->headerRevision),
    @(route.modalPresentationStyle),
    @((unsigned long long)(uintptr_t)bar),
    @((unsigned long long)(uintptr_t)item),
  ];
  if (applied && [applied isEqualToArray:nextKey]) return;
  objc_setAssociatedObject(cacheOwner, &kPeachAppliedHeaderAppearanceKey, nextKey, OBJC_ASSOCIATION_COPY_NONATOMIC);
  if (nativeDefaults)
    objc_setAssociatedObject(otherOwner, &kPeachAppliedHeaderAppearanceKey, nil, OBJC_ASSOCIATION_COPY_NONATOMIC);
  const std::optional<peach_container::BarImage> backIcon = header.backIcon;
  __weak PeachRouteController* weakRoute = route;
  UIImage* indicator = backIcon ? PeachRecordBarImage(*backIcon, route, ^(UIImage* image) {
    if (!image) return;
    void (^apply)(void) = ^{
      PeachRouteController* current = weakRoute;
      if (!current || current->header.backIcon != backIcon) return;
      UINavigationItem* currentItem = (current.contentController ?: current).navigationItem;
      if (nativeDefaults) {
        UINavigationController* owner = current.modalNavigation ?: current.navigationController;
        if (owner) {
          objc_setAssociatedObject(owner.navigationBar, &kPeachAppliedHeaderAppearanceKey, nil, OBJC_ASSOCIATION_COPY_NONATOMIC);
          const StackHeader resolved = PeachResolveStackHeader(current->cssCore, current->routeNode, current->header);
          PeachApplyNativeHeaderAppearance(currentItem, owner.navigationBar, resolved, current->colors, image);
        }
        return;
      }
      objc_setAssociatedObject(currentItem, &kPeachAppliedHeaderAppearanceKey, nil, OBJC_ASSOCIATION_COPY_NONATOMIC);
      UINavigationBarAppearance* standard = [currentItem.standardAppearance copy];
      UINavigationBarAppearance* edge = [currentItem.scrollEdgeAppearance copy];
      [standard setBackIndicatorImage:image transitionMaskImage:image];
      [edge setBackIndicatorImage:image transitionMaskImage:image];
      currentItem.standardAppearance = standard;
      currentItem.scrollEdgeAppearance = edge;
      currentItem.compactAppearance = standard;
      currentItem.compactScrollEdgeAppearance = edge;
    };
    id<UIViewControllerTransitionCoordinator> transition = weakRoute.transitionCoordinator;
    if (![transition animateAlongsideTransition:nil completion:^(id<UIViewControllerTransitionCoordinatorContext>) { apply(); }])
      apply();
  }) : nil;
  if (nativeDefaults) PeachApplyNativeHeaderAppearance(item, bar, header, route->colors, indicator);
  else {
    UINavigationBarAppearance* appearance = [UINavigationBarAppearance new];
    const BOOL hasBackground = route->colors.backgroundExplicit;
    const BOOL transparent = header.transparent.value_or(false) ||
      (!hasBackground && route.modalPresentationStyle == UIModalPresentationFormSheet);
    if (transparent) [appearance configureWithTransparentBackground];
    else [appearance configureWithOpaqueBackground];
    if (!transparent || hasBackground)
      appearance.backgroundColor = PeachRecordColor(route->colors.background) ?: UIColor.clearColor;
    appearance.backgroundEffect = PeachBlurEffect(PeachRecordString(header.blurEffect));
    if (!header.shadowVisible.value_or(false)) appearance.shadowColor = nil;
    appearance.titleTextAttributes = header.titleStyle ? PeachBarTitleAttributes(*header.titleStyle, 17, UIFontWeightSemibold)
      : @{NSForegroundColorAttributeName: PeachRecordColor(route->colors.title) ?: UIColor.clearColor};
    if (header.largeTitleStyle)
      appearance.largeTitleTextAttributes = PeachBarTitleAttributes(*header.largeTitleStyle, 34, UIFontWeightBold);
    UINavigationBarAppearance* scrollEdge = appearance;
    UIColor* background = PeachRecordColor(header.largeBackgroundColor);
    const BOOL hideLargeShadow = !header.largeTitleShadowVisible.value_or(false);
    if (background || hideLargeShadow) {
      scrollEdge = [appearance copy];
      if (UIColor* color = background) {
        if (CGColorGetAlpha(color.CGColor) == 0) [scrollEdge configureWithTransparentBackground];
        else scrollEdge.backgroundColor = color;
      }
      if (hideLargeShadow) scrollEdge.shadowColor = nil;
    }
    if (indicator) {
      [appearance setBackIndicatorImage:indicator transitionMaskImage:indicator];
      if (scrollEdge != appearance) [scrollEdge setBackIndicatorImage:indicator transitionMaskImage:indicator];
    }
    if (!PeachSameNavigationValue(item.standardAppearance, appearance)) item.standardAppearance = appearance;
    if (!PeachSameNavigationValue(item.scrollEdgeAppearance, scrollEdge)) item.scrollEdgeAppearance = scrollEdge;
    if (!PeachSameNavigationValue(item.compactAppearance, appearance)) item.compactAppearance = appearance;
    if (!PeachSameNavigationValue(item.compactScrollEdgeAppearance, scrollEdge)) item.compactScrollEdgeAppearance = scrollEdge;
  }
}

- (BOOL)usesCSSColors {
  for (const StackRoute& route : _specRoutes) {
    if ((route.header.titleStyle && route.header.titleStyle->className && !route.header.titleStyle->className->empty()) ||
        (route.header.largeTitleStyle && route.header.largeTitleStyle->className && !route.header.largeTitleStyle->className->empty()))
      return YES;
  }
  return NO;
}

- (void)updateCSSColors:(peach_node)node core:(peach_core*)core {
  (void)node;
  _cssCore = core;
  for (PeachRouteController* route in _routes.allValues) {
    route->cssCore = core;
    ++route->headerRevision;
    UINavigationController* nav = route.modalNavigation ?: route.navigationController ?: _controller;
    if (nav && !route.headerHidden) {
      UINavigationItem* item = (route.contentController ?: route).navigationItem;
      applyHeaderAppearance(route, item, nav, _barStyle);
    }
  }
}

- (void)showHeader:(PeachRouteController*)route animated:(BOOL)animated {
  UINavigationController* navigation = route.modalNavigation ?: _controller;
  UIViewController* screen = route.contentController ?: route;
  UINavigationItem* item = screen.navigationItem;
  if (@available(iOS 27.0, *)) {
    const auto behavior = route->header.minimizationBehavior.value_or("");
    const auto adjustment = route->header.safeAreaAdjustment.value_or("");
    const UIBarMinimizationBehavior minimize = behavior == "onScrollDown"
      ? UIBarMinimizationBehaviorOnScrollDown : behavior == "onScrollUp"
      ? UIBarMinimizationBehaviorOnScrollUp : behavior == "never"
      ? UIBarMinimizationBehaviorNever : UIBarMinimizationBehaviorAutomatic;
    const UIBarMinimizationRestorationBehavior restore = route->header.restorationBehavior == "atScrollEdge"
      ? UIBarMinimizationRestorationBehaviorAtScrollEdge : UIBarMinimizationRestorationBehaviorAutomatic;
    const UIBarMinimizationSafeAreaAdjustment safeArea = adjustment == "enabled"
      ? UIBarMinimizationSafeAreaAdjustmentEnabled : adjustment == "disabled"
      ? UIBarMinimizationSafeAreaAdjustmentDisabled : UIBarMinimizationSafeAreaAdjustmentAutomatic;
    UIBarMinimization* minimization = item.navigationBarMinimization;
    if (minimization.minimizationBehavior != minimize || minimization.restorationBehavior != restore ||
        minimization.safeAreaAdjustment != safeArea) {
      minimization.minimizationBehavior = minimize;
      minimization.restorationBehavior = restore;
      minimization.safeAreaAdjustment = safeArea;
      item.navigationBarMinimization = minimization;
    }
  }
  UIScrollView* scroll = nil;
  if (route->header.largeTitleEnabled.value_or(false) || route.search) {
    for (UIView* candidate = route.contentView; candidate; candidate = candidate.subviews.firstObject) {
      if (![candidate isKindOfClass:UIScrollView.class]) continue;
      scroll = static_cast<UIScrollView*>(candidate);
      break;
    }
  }
  UIScrollView* registered = route.headerScrollView;
  if (scroll || registered) {
    UIScrollView* current = [screen contentScrollViewForEdge:NSDirectionalRectEdgeTop];
    if (!current || current == scroll || current == registered) {
      if (current != scroll || registered != scroll)
        [screen setContentScrollView:scroll forEdge:NSDirectionalRectEdgeTop];
      route.headerScrollView = scroll;
    }
  }
  if (!route.headerHidden) applyHeaderAppearance(route, item, navigation, _barStyle);
  if (navigation.navigationBarHidden != route.headerHidden)
    [navigation setNavigationBarHidden:route.headerHidden animated:animated];
  const BOOL toolbarVisible = PeachToolbarVisible(screen);
  if (navigation.toolbarHidden == toolbarVisible)
    [navigation setToolbarHidden:!toolbarVisible animated:animated];
  [self syncGestureRecognizersForRoute:route navigation:navigation];
}
- (void)syncGestureRecognizersForRoute:(PeachRouteController*)route navigation:(UINavigationController*)navigation {
  [self syncGestureRecognizersForRoute:route navigation:navigation
                              popRoute:navigation == _controller ? [self interactivePopRoute] : nil];
}
- (void)syncGestureRecognizersForRoute:(PeachRouteController*)route navigation:(UINavigationController*)navigation
                              popRoute:(PeachRouteController*)popRoute {
  PeachRouteController* active = popRoute ?: route;
  BOOL fullScreen = NO;
  const BOOL custom = [self usesCustomGestureForRoute:active fullScreen:&fullScreen];
  // uikit relates every enabled recognizer above a touch, so a stack with nothing to pop keeps its two disabled.
  const BOOL edgePopEnabled = active.gestureEnabled && !custom && (popRoute || navigation != _controller);
  if (navigation.interactivePopGestureRecognizer.enabled != edgePopEnabled)
    navigation.interactivePopGestureRecognizer.enabled = edgePopEnabled;
  if (@available(iOS 26.0, *)) {
    const BOOL contentPopEnabled = edgePopEnabled && fullScreen;
    if (navigation.interactiveContentPopGestureRecognizer.enabled != contentPopEnabled)
      navigation.interactiveContentPopGestureRecognizer.enabled = contentPopEnabled;
  }
  if (navigation != _controller) return;
  const BOOL canUseCustom = custom && popRoute != nil &&
    active.gestureEnabled && !active.guardsRemoval;
  const BOOL rtl = _controller.view.effectiveUserInterfaceLayoutDirection == UIUserInterfaceLayoutDirectionRightToLeft;
  UIGestureRecognizer* expected = canUseCustom ? (fullScreen ? _fullSwipe : rtl ? _rightSwipe : _leftSwipe) : nil;
  for (UIGestureRecognizer* gesture in @[_fullSwipe, _leftSwipe, _rightSwipe]) {
    const BOOL activeDrag = gesture.state == UIGestureRecognizerStateBegan ||
      gesture.state == UIGestureRecognizerStateChanged;
    const BOOL enable = gesture == expected || activeDrag;
    if (gesture.enabled != enable) gesture.enabled = enable;
  }
}
- (id<UIViewControllerAnimatedTransitioning>)navigationController:(UINavigationController*)navigation
  animationControllerForOperation:(UINavigationControllerOperation)operation
  fromViewController:(UIViewController*)fromViewController
  toViewController:(UIViewController*)toViewController {
  _delegateAnimator = nil;
  _animatorDelegate = nil;
  UIViewController* controller = operation == UINavigationControllerOperationPush ? toViewController : fromViewController;
  if (![controller isKindOfClass:PeachRouteController.class]) return nil;
  PeachRouteController* route = static_cast<PeachRouteController*>(controller);
  if (route.skipAnimation) return [PeachImmediateStackAnimator new];
  id<UINavigationControllerDelegate> delegate = (id<UINavigationControllerDelegate>)route.routeTransitionDelegate;
  if ([delegate respondsToSelector:_cmd]) {
    _delegateAnimator = [delegate navigationController:navigation animationControllerForOperation:operation
      fromViewController:fromViewController toViewController:toViewController];
    if (_delegateAnimator) {
      _animatorDelegate = delegate;
      return _delegateAnimator;
    }
  }
  if (_swipeTransition && operation == UINavigationControllerOperationPop)
    return [[PeachStackAnimator alloc] initForSwipe:route fullScreen:_isFullSwipe];
  if (route.zoom || [route.animation isEqualToString:@"default"] || [route.animation isEqualToString:@"flip"]) return nil;
  const BOOL pushing = operation == UINavigationControllerOperationPush;
  if (!pushing && navigation.interactivePopGestureRecognizer.state == UIGestureRecognizerStateBegan) return nil;
  if (@available(iOS 26.0, *))
    if (!pushing && navigation.interactiveContentPopGestureRecognizer.state == UIGestureRecognizerStateBegan) return nil;
  return [[PeachStackAnimator alloc] initWithRoute:route pushing:pushing];
}
- (void)reportNativePopTo:(PeachRouteController*)route retaining:(UIView*)outgoingView {
  if (!_changed || _reportedNativePop || _pendingStack || _controller.topViewController != route ||
      _controller.viewControllers.count >= _expected.count) return;
  _reportedNativePop = YES;
  if (outgoingView) [_transitionViews addObject:outgoingView];
  _changed(route.routeKey, @"dismissed", YES);
}
- (void)navigationController:(UINavigationController*)navigation willShowViewController:(UIViewController*)controller animated:(BOOL)animated {
  PeachRouteController* route = static_cast<PeachRouteController*>(controller);
  id<UIViewControllerTransitionCoordinator> transition = route.transitionCoordinator ?: navigation.transitionCoordinator;
  PeachClearTableSelectionsInView(route.viewIfLoaded, transition, animated);
  [self showHeader:route animated:animated];
  if (!transition) return;
  UIViewController* from = [transition viewControllerForKey:UITransitionContextFromViewControllerKey];
  id tabs = navigation.tabBarController.delegate;
  if ([tabs isKindOfClass:PeachTabs.class] && ![navigation.viewControllers containsObject:from])
    [static_cast<PeachTabs*>(tabs) prepareStack:navigation popping:transition];
  if (!transition.isInteractive) {
    // a tapped back pop is already committed: tell react now so a quick tap onto
    // another row during the pop animation pushes onto the revealed stack.
    [self reportNativePopTo:route retaining:from.viewIfLoaded];
    return;
  }
  // the revealed route can accept a tap while uikit finishes the committed pop.
  __weak PeachNavigation* weakSelf = self;
  [transition notifyWhenInteractionChangesUsingBlock:^(id<UIViewControllerTransitionCoordinatorContext> context) {
    if (context.isCancelled) return;
    UIViewController* from = [context viewControllerForKey:UITransitionContextFromViewControllerKey];
    [weakSelf reportNativePopTo:route retaining:from.viewIfLoaded];
  }];
}
- (void)navigationController:(UINavigationController*)navigation didShowViewController:(UIViewController*)controller animated:(BOOL)animated {
  if (navigation.topViewController != controller) return;
  id tabs = navigation.tabBarController.delegate;
  if ([tabs isKindOfClass:PeachTabs.class]) [static_cast<PeachTabs*>(tabs) stackDidShow:navigation];
  _delegateAnimator = nil;
  _animatorDelegate = nil;
  const BOOL toolbarVisible = PeachToolbarVisible(controller);
  if (navigation.toolbarHidden == toolbarVisible)
    [navigation setToolbarHidden:!toolbarVisible animated:NO];
  [_transitionViews removeAllObjects];
  if (animated && _retiring.count) {
    // separate offscreen route unmount from uikit's transition-completion frame and active scrolls.
    __weak PeachNavigation* weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 16 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
      [weakSelf scheduleRetireRoutes:40];
    });
  } else {
    [self scheduleRetireRoutes:40];
  }
  PeachRouteController* route = static_cast<PeachRouteController*>(controller);
  // uikit still reports the finished transition here, so the settled stack says whether anything can pop.
  [self syncGestureRecognizersForRoute:route navigation:navigation
                              popRoute:navigation == _controller && navigation.viewControllers.count > 1 ? route : nil];
  [self reportNativePopTo:route retaining:nil];
  _reportedNativePop = NO;
}
- (id<UIViewControllerInteractiveTransitioning>)navigationController:(UINavigationController*)navigation
    interactionControllerForAnimationController:(id<UIViewControllerAnimatedTransitioning>)animator {
  if (!_swipeTransition && animator == _delegateAnimator && [_animatorDelegate respondsToSelector:_cmd])
    return [_animatorDelegate navigationController:navigation interactionControllerForAnimationController:animator];
  return _swipeTransition;
}
- (void)handleSwipe:(UIPanGestureRecognizer*)gesture {
  UIView* view = gesture.view;
  if (gesture.state == UIGestureRecognizerStateBegan) {
    PeachRouteController* route = static_cast<PeachRouteController*>(_controller.topViewController);
    _verticalSwipe = route.verticalGesture;
    _isFullSwipe = gesture == _fullSwipe;
    _swipeTransition = [UIPercentDrivenInteractiveTransition new];
    _swipeTransition.completionCurve = UIViewAnimationCurveEaseOut;
    if (![_controller popViewControllerAnimated:YES]) _swipeTransition = nil;
    return;
  }
  if (!_swipeTransition) return;
  const CGPoint translation = [gesture translationInView:view];
  const CGPoint velocity = [gesture velocityInView:view];
  const BOOL rtl = view.effectiveUserInterfaceLayoutDirection == UIUserInterfaceLayoutDirectionRightToLeft;
  const CGFloat direction = rtl ? -1 : 1;
  const CGFloat distance = _verticalSwipe ? view.bounds.size.height : view.bounds.size.width;
  const CGFloat travel = _verticalSwipe ? translation.y : direction * translation.x;
  const CGFloat speed = _verticalSwipe ? velocity.y : direction * velocity.x;
  if (gesture.state == UIGestureRecognizerStateChanged) {
    [_swipeTransition updateInteractiveTransition:MAX(0, MIN(1, travel / MAX(distance, 1)))];
  } else {
    if (gesture.state == UIGestureRecognizerStateEnded && travel + speed * 0.3 > distance / 2)
      [_swipeTransition finishInteractiveTransition];
    else [_swipeTransition cancelInteractiveTransition];
    _swipeTransition = nil;
    if ([_controller.topViewController isKindOfClass:PeachRouteController.class])
      [self syncGestureRecognizersForRoute:static_cast<PeachRouteController*>(_controller.topViewController)
        navigation:_controller];
  }
}
- (BOOL)gestureRecognizer:(UIGestureRecognizer*)recognizer
    shouldBeRequiredToFailByGestureRecognizer:(UIGestureRecognizer*)other {
#if PEACH_NATIVE_WEBGPU
  if (recognizer == _controller.interactivePopGestureRecognizer && [other isKindOfClass:PeachWorldPan.class])
    return [self canPopInteractively];
#endif
  if (![other.view isKindOfClass:UIScrollView.class]) return NO;
  UIScrollView* scroll = static_cast<UIScrollView*>(other.view);
  if (other != scroll.panGestureRecognizer) return NO;
  const UIEdgeInsets insets = scroll.adjustedContentInset;
  if (scroll.contentSize.width + insets.left + insets.right <= scroll.bounds.size.width) return NO;
  if (![self canPopInteractively]) return NO;
  if (recognizer == _controller.interactivePopGestureRecognizer) return YES;
  if (@available(iOS 26.0, *)) {
    if (recognizer == _controller.interactiveContentPopGestureRecognizer) {
      const CGFloat width = _controller.view.bounds.size.width;
      const CGFloat x = [recognizer locationInView:_controller.view].x;
      const BOOL rtl = _controller.view.effectiveUserInterfaceLayoutDirection == UIUserInterfaceLayoutDirectionRightToLeft;
      // native edge wins at 4 pt and yields to the scroller at 5 pt.
      return (rtl ? width - x : x) < 5;
    }
  }
  return NO;
}
- (PeachRouteController*)interactivePopRoute {
  // during an interactive pop or its cancel animation, uikit already removed the
  // popping controller from viewControllers while keeping it as the transition's
  // fromViewController; resolve it so mid-cancel re-grabs work like stock uikit.
  id<UIViewControllerTransitionCoordinator> transition = _controller.transitionCoordinator;
  if (transition) {
    UIViewController* from = [transition viewControllerForKey:UITransitionContextFromViewControllerKey];
    UIViewController* to = [transition viewControllerForKey:UITransitionContextToViewControllerKey];
    if (from != to && to == _controller.topViewController &&
        [from isKindOfClass:PeachRouteController.class] &&
        ![_controller.viewControllers containsObject:from]) {
      return static_cast<PeachRouteController*>(from);
    }
  }
  if (_controller.viewControllers.count <= 1) return nil;
  UIViewController* top = _controller.topViewController;
  return [top isKindOfClass:PeachRouteController.class] ? static_cast<PeachRouteController*>(top) : nil;
}
- (BOOL)usesCustomGestureForRoute:(PeachRouteController*)route fullScreen:(BOOL*)outFullScreen {
  const BOOL matches = route.animationMatchesGesture && ![route.animation isEqualToString:@"default"] &&
    ![route.animation isEqualToString:@"flip"];
  BOOL fullScreen;
  BOOL custom;
  if (@available(iOS 26.0, *)) {
    fullScreen = !route.fullScreenGestureEnabled || route.fullScreenGestureEnabled.boolValue;
    custom = matches || (route.verticalGesture && fullScreen);
  } else {
    fullScreen = route.fullScreenGestureEnabled.boolValue;
    custom = matches || fullScreen;
  }
  if (outFullScreen) *outFullScreen = fullScreen;
  return custom && !route.zoom && !route.skipAnimation;
}
- (BOOL)canPopInteractively {
  PeachRouteController* route = [self interactivePopRoute];
  return route && route.gestureEnabled && !route.guardsRemoval;
}
- (void)contentPopChanged:(UIGestureRecognizer*)recognizer {
  if (recognizer.state != UIGestureRecognizerStateBegan) return;
  UIView* content = [self interactivePopRoute].contentView;
  if ([content isKindOfClass:PeachInputView.class]) {
    PeachCancelTouchesInView(static_cast<PeachInputView*>(content));
  }
}
- (BOOL)gestureRecognizerShouldBegin:(UIGestureRecognizer*)recognizer {
  PeachRouteController* route = [self interactivePopRoute];
  if (!route || !route.gestureEnabled || route.guardsRemoval) return NO;
  BOOL fullScreen = NO;
  const BOOL custom = [self usesCustomGestureForRoute:route fullScreen:&fullScreen];
  BOOL systemContentGesture = NO;
  if (@available(iOS 26.0, *))
    systemContentGesture = recognizer == _controller.interactiveContentPopGestureRecognizer;
  const BOOL customPan = recognizer == _fullSwipe;
  const BOOL customRecognizer = customPan || recognizer == _leftSwipe || recognizer == _rightSwipe;
  const BOOL rtl = _controller.view.effectiveUserInterfaceLayoutDirection == UIUserInterfaceLayoutDirectionRightToLeft;
  if (customRecognizer) {
    if (_controller.transitionCoordinator) return NO;
    UIGestureRecognizer* expected = fullScreen ? _fullSwipe : rtl ? _rightSwipe : _leftSwipe;
    if (!custom || recognizer != expected) return NO;
    const CGPoint velocity = [static_cast<UIPanGestureRecognizer*>(recognizer) velocityInView:_controller.view];
    if (route.verticalGesture ? velocity.y <= fabs(velocity.x) : (rtl ? -velocity.x : velocity.x) <= fabs(velocity.y))
      return NO;
  } else if (custom || (systemContentGesture && !fullScreen)) return NO;
  if (customPan || systemContentGesture) {
    const auto& distances = route->gestureResponseDistance;
    CGPoint point = [recognizer locationInView:_controller.view];
    if (rtl) point.x = _controller.view.bounds.size.width - point.x;
    const auto none = peach_container::StackGestureDistance{};
    const auto& edges = distances ? *distances : none;
    const CGFloat start = edges.start.value_or(-1), end = edges.end.value_or(-1);
    const CGFloat top = edges.top.value_or(-1), bottom = edges.bottom.value_or(-1);
    if ((start != -1 && point.x < start) || (end != -1 && point.x > end) ||
        (top != -1 && point.y < top) || (bottom != -1 && point.y > bottom)) return NO;
  }
  if ([route.contentView isKindOfClass:PeachInputView.class]) {
    auto* content = static_cast<PeachInputView*>(route.contentView);
    // css projection can place the touched descendant outside its gesture peer's uikit view.
    if (systemContentGesture || customPan) {
      using namespace peach::input;
      const uint8_t direction = customPan && route.verticalGesture ? touch_action::kPanUp
          : rtl ? touch_action::kPanRight : touch_action::kPanLeft;
      if (PeachContentOwnsPan(content, recognizer, direction)) return NO;
    }
    // uikit can ask whether content pop may begin before a competing pan wins.
    if (!systemContentGesture) PeachCancelTouchesInView(content);
  }
  return YES;
}
- (BOOL)blocksTabReselect {
  NSArray<UIViewController*>* stack = _controller.viewControllers;
  if (stack.count <= 1) return NO;
  if (_controller.transitionCoordinator) return YES;
  for (NSUInteger index = 1; index < stack.count; ++index)
    if (static_cast<PeachRouteController*>(stack[index]).guardsRemoval) return YES;
  return NO;
}
- (BOOL)popToRootFromTab {
  NSArray<UIViewController*>* stack = _controller.viewControllers;
  if (stack.count <= 1) return NO;
  if (_controller.transitionCoordinator) return YES;
  for (NSUInteger index = 1; index < stack.count; ++index) {
    if (static_cast<PeachRouteController*>(stack[index]).guardsRemoval) {
      if (_emit) _emit(@"dismissRequested", @{@"key": static_cast<PeachRouteController*>(stack.firstObject).routeKey,
        @"source": static_cast<PeachRouteController*>(stack.lastObject).routeKey});
      return YES;
    }
  }
  [_controller popToRootViewControllerAnimated:YES];
  return YES;
}
- (void)detach {
  _pendingStack = nil;
  _pendingModals = nil;
  _reportedNativePop = NO;
  _controller.delegate = nil;
  _controller.interactivePopGestureRecognizer.delegate = nil;
  if (@available(iOS 26.0, *)) {
    UIGestureRecognizer* contentPop = _controller.interactiveContentPopGestureRecognizer;
    contentPop.delegate = nil;
    [contentPop removeTarget:self action:@selector(contentPopChanged:)];
  }
  if (_presented.count) [_controller dismissViewControllerAnimated:NO completion:nil];
  PeachDetachController(_controller);
  _changed = nil;
  _emit = nil;
}
- (void)dealloc { [self detach]; }
@end
