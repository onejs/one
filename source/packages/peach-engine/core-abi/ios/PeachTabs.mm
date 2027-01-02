#import "PeachTabs.h"
#import "PeachImage.h"
#import "PeachMount.h"
#import "PeachNavigation.h"
#import "PeachViewPool.h"
#include "One-Swift.h"
#include "../../native/core/containers/tabs_record.h"

#include <algorithm>

// react-native-screens' RNSTabsHostIOS and RNSTabsScreenIOS on UIKit's UITabBarController,
// following RNSTabBarController.mm: native owns the selection, javascript requests a tab with
// the provenance it last saw, and every selection is reported with its new provenance.

@class PeachTabs;
@interface PeachTabs ()
- (void)screen:(NSString*)key event:(NSString*)event;
- (void)reportBarHeight;
@end

@interface PeachTabScreenController : UIViewController <PeachScrollScreen> {
 @public
  peach_container::TabScreen spec;
  bool configured;
  std::optional<std::string> appliedSystemItem;
  std::optional<peach_container::TabAppearance> appliedStandardAppearance, appliedScrollEdgeAppearance;
  std::optional<peach_container::BarImage> appliedNormalIcon, appliedSelectedIcon;
}
@property(nonatomic, copy) NSString* screenKey;
@property(nonatomic, weak) PeachTabs* owner;
@property(nonatomic, weak) UITab* nativeTab;
@property(nonatomic) BOOL hasLaidOutInWindow;
@property(nonatomic, strong) UITabBarItem* cachedSystemTab;
@end

static BOOL sameTabValue(id a, id b) {
  return a == b || [a isEqual:b];
}
@implementation PeachTabScreenController
- (void)viewWillAppear:(BOOL)animated { [super viewWillAppear:animated]; [self.owner screen:self.screenKey event:@"willAppear"]; }
- (void)viewDidAppear:(BOOL)animated { [super viewDidAppear:animated]; [self.owner screen:self.screenKey event:@"didAppear"]; }
- (void)viewWillDisappear:(BOOL)animated { [super viewWillDisappear:animated]; [self.owner screen:self.screenKey event:@"willDisappear"]; }
- (void)viewDidDisappear:(BOOL)animated { [super viewDidDisappear:animated]; [self.owner screen:self.screenKey event:@"didDisappear"]; }
- (void)viewDidLayoutSubviews { [super viewDidLayoutSubviews]; [self.owner reportBarHeight]; }
- (void)viewSafeAreaInsetsDidChange { [super viewSafeAreaInsetsDidChange]; [self.owner reportBarHeight]; }
// a hidden tab keeps its text rasters for the next switch, as uikit keeps a label's contents,
// and drops them when memory runs low.
- (void)didReceiveMemoryWarning {
  [super didReceiveMemoryWarning];
  PeachDiscardDetachedRasters(self.viewIfLoaded);
}
@end

@interface PeachTabBarController : UITabBarController
@property(nonatomic, copy) void (^selectionChanged)(void);
@property(nonatomic) BOOL applying;
@end
@implementation PeachTabBarController
- (void)setSelectedIndex:(NSUInteger)index { [super setSelectedIndex:index]; if (!self.applying && self.selectionChanged) self.selectionChanged(); }
- (void)setSelectedViewController:(UIViewController*)controller { [super setSelectedViewController:controller]; if (!self.applying && self.selectionChanged) self.selectionChanged(); }
@end

@interface PeachTabAccessoryView : UIView
@end

@implementation PeachTabAccessoryView
- (CGSize)sizeThatFits:(CGSize)size { return size; }
@end

// holds a layout's own tab bar where the system bar sits; touches beside its content reach the tab
@interface PeachTabBarSlot : UIView
@end

@implementation PeachTabBarSlot
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
  UIView* hit = [super hitTest:point withEvent:event];
  return hit == self ? nil : hit;
}
@end

static UIFont* tabTitleFont(const peach_container::TabItemState& state) {
  NSString* family = PeachRecordString(state.tabBarItemTitleFontFamily);
  // rctfont: the system family, 14 points and regular weight unless the props name others.
  const CGFloat size = state.tabBarItemTitleFontSize.value_or(0) ?: 14;
  NSString* weightName = PeachRecordString(state.tabBarItemTitleFontWeight);
  const NSUInteger numeric = [weightName isEqualToString:@"bold"] ? 700 : weightName.integerValue;
  const UIFontWeight weight = numeric ? PeachFontWeight(numeric) : UIFontWeightRegular;
  UIFont* font = PeachResolveBarFont(family, size, weight);
  if (state.tabBarItemTitleFontStyle == "italic") {
    UIFontDescriptor* italic = [font.fontDescriptor fontDescriptorWithSymbolicTraits:
      font.fontDescriptor.symbolicTraits | UIFontDescriptorTraitItalic];
    if (italic) font = [UIFont fontWithDescriptor:italic size:size];
  }
  return font;
}

static void configureState(UITabBarItemStateAppearance* appearance,
                           const std::optional<peach_container::TabItemState>& state) {
  if (!state) return;
  NSMutableDictionary* attributes = [NSMutableDictionary dictionary];
  if (state->tabBarItemTitleFontFamily || state->tabBarItemTitleFontSize || state->tabBarItemTitleFontWeight ||
      state->tabBarItemTitleFontStyle)
    attributes[NSFontAttributeName] = tabTitleFont(*state);
  if (UIColor* color = PeachRecordColor(state->tabBarItemTitleFontColor)) attributes[NSForegroundColorAttributeName] = color;
  if (attributes.count) appearance.titleTextAttributes = attributes;
  if (UIColor* color = PeachRecordColor(state->tabBarItemBadgeBackgroundColor)) appearance.badgeBackgroundColor = color;
  if (UIColor* color = PeachRecordColor(state->tabBarItemBadgeTextColor))
    appearance.badgeTextAttributes = @{NSForegroundColorAttributeName: color};
  if (UIColor* color = PeachRecordColor(state->tabBarItemIconColor)) appearance.iconColor = color;
  if (const auto& offset = state->tabBarItemTitlePositionAdjustment)
    appearance.titlePositionAdjustment = UIOffsetMake(offset->horizontal.value_or(0), offset->vertical.value_or(0));
}

static void configureItem(UITabBarItemAppearance* appearance,
                          const std::optional<peach_container::TabItemAppearance>& item) {
  if (!item) return;
  configureState(appearance.normal, item->normal);
  configureState(appearance.selected, item->selected);
  configureState(appearance.focused, item->focused);
  configureState(appearance.disabled, item->disabled);
}

static UITabBarAppearance* tabBarAppearance(const std::optional<peach_container::TabAppearance>& props) {
  if (!props) return nil;
  UITabBarAppearance* appearance = [UITabBarAppearance new];
  if (UIColor* color = PeachRecordColor(props->tabBarBackgroundColor)) appearance.backgroundColor = color;
  NSString* blur = PeachRecordString(props->tabBarBlurEffect);
  if (blur && ![blur isEqualToString:@"systemDefault"]) appearance.backgroundEffect = PeachBlurEffect(blur);
  if (UIColor* color = PeachRecordColor(props->tabBarShadowColor)) appearance.shadowColor = color;
  configureItem(appearance.stackedLayoutAppearance, props->stacked);
  configureItem(appearance.inlineLayoutAppearance, props->inline_);
  configureItem(appearance.compactInlineLayoutAppearance, props->compactInline);
  return appearance;
}

static UITabBarSystemItem systemItem(NSString* name) {
  NSDictionary<NSString*, NSNumber*>* items = @{@"bookmarks": @(UITabBarSystemItemBookmarks),
    @"contacts": @(UITabBarSystemItemContacts), @"downloads": @(UITabBarSystemItemDownloads),
    @"favorites": @(UITabBarSystemItemFavorites), @"featured": @(UITabBarSystemItemFeatured),
    @"history": @(UITabBarSystemItemHistory), @"more": @(UITabBarSystemItemMore),
    @"mostRecent": @(UITabBarSystemItemMostRecent), @"mostViewed": @(UITabBarSystemItemMostViewed),
    @"recents": @(UITabBarSystemItemRecents), @"search": @(UITabBarSystemItemSearch),
    @"topRated": @(UITabBarSystemItemTopRated)};
  return static_cast<UITabBarSystemItem>(items[name].integerValue);
}

// a OneTabIcon node, drawn at its laid-out size into a template image that the tab bar tints
static UIImage* PeachTabIconImage(id<PeachViewLookup> views, const std::optional<double>& node) {
  if (!node) return nil;
  UIView* view = [views viewForNode:static_cast<peach_node>(*node)];
  const CGSize size = [views layoutSizeForNode:static_cast<peach_node>(*node)];
  if (!view || size.width <= 0 || size.height <= 0) return nil;
  UIImage* image = [[[UIGraphicsImageRenderer alloc] initWithSize:size]
    imageWithActions:^(UIGraphicsImageRendererContext* context) { [view.layer renderInContext:context.CGContext]; }];
  return [image imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate];
}

@interface PeachTabs () <UITabBarControllerDelegate>
@end
@implementation PeachTabs {
  PeachTabBarController* _controller;
  // react-native-screens' layoutDirection; unspecified follows the document
  UISemanticContentAttribute _layoutDirection;
  NSMutableArray<NSNumber*>* _children;
  NSMutableDictionary<NSNumber*, PeachTabScreenController*>* _screens;
  __weak UIView* _accessoryContent;
  id _accessory;
  NSString* _transitionDelegateName;
  id<UITabBarControllerDelegate> _transitionDelegate;
  std::optional<peach_container::Tabs> _spec;
  std::optional<std::pair<std::string, double>> _request;
  PeachContainerEmit _emit;
  NSString* _selectedKey;
  int _provenance;
  int _uiProvenance;
  BOOL _hasState;
  BOOL _hasUIState;
  BOOL _usesNativeTabItems;
  BOOL _updatingTabItems;
  BOOL _appliesTabBarVisibility;
  BOOL _updatingTabBarVisibility;
  std::optional<peach_container::Tabs> _mountedSpec;
  NSArray<NSNumber*>* _mountedChildren;
  CGRect _mountedBounds;
  peach_node _accessoryNode;
  __weak UIView* _barContent;
  PeachTabBarSlot* _barSlot;
  CGFloat _reportedBarHeight;
}

- (instancetype)init {
  self = [super init];
  if (self) {
    _controller = [PeachTabBarController new];
    _controller.delegate = self;
    __weak PeachTabs* weakSelf = self;
    _controller.selectionChanged = ^{ [weakSelf reconcile]; };
    if (PeachDocumentDirection() != UISemanticContentAttributeUnspecified) [self followDocumentDirection];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(followDocumentDirection)
                                               name:PeachDocumentDirectionChanged object:nil];
    _children = [NSMutableArray array];
    _screens = [NSMutableDictionary dictionary];
  }
  return self;
}

- (void)followDocumentDirection {
  const UISemanticContentAttribute direction =
    _layoutDirection == UISemanticContentAttributeUnspecified ? PeachDocumentDirection() : _layoutDirection;
  _controller.view.semanticContentAttribute = direction;
  _controller.tabBar.semanticContentAttribute = direction;
  // the tab bar orders its items by the controller's trait, which the document sets on the scene
  if (_layoutDirection != UISemanticContentAttributeUnspecified)
    _controller.traitOverrides.layoutDirection = _layoutDirection == UISemanticContentAttributeForceRightToLeft
      ? UITraitEnvironmentLayoutDirectionRightToLeft : UITraitEnvironmentLayoutDirectionLeftToRight;
  else if ([_controller.traitOverrides containsTrait:UITraitLayoutDirection.class])
    [_controller.traitOverrides removeTrait:UITraitLayoutDirection.class];
}

- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readTabs({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid tabs record"];
  NSString* name = PeachRecordString(spec->transitioningDelegate);
  if (name != _transitionDelegateName && ![name isEqualToString:_transitionDelegateName]) {
    NSObject* delegate = name ? [OneNavigationTransitions makeDelegate:name] : nil;
    if (name && ![delegate conformsToProtocol:@protocol(UITabBarControllerDelegate)])
      [NSException raise:NSInvalidArgumentException format:@"transition delegate %@ must implement UITabBarControllerDelegate", name];
    _transitionDelegateName = name;
    _transitionDelegate = (id<UITabBarControllerDelegate>)delegate;
  }
  _spec = std::move(spec);
  _emit = [emit copy];
}

- (void)child:(peach_node)node { [_children addObject:@(node)]; }

- (id)nativeHandleObject { return _controller.parentViewController ? _controller : nil; }

- (BOOL)ownsView:(UIView*)view {
  if (view == _accessoryContent || (view && view == _barContent)) return YES;
  for (PeachTabScreenController* screen in _screens.allValues)
    if (screen.isViewLoaded && screen.view == view) return YES;
  return NO;
}

- (void)screen:(NSString*)key event:(NSString*)event {
  if (_emit && key.length && event.length) _emit(event, @{@"screenKey": key});
}

- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (!_controller.parentViewController) {
    UIViewController* parent = PeachContainingController(container);
    NSAssert(parent, @"tabs require a containing view controller");
    PeachAttachController(parent, _controller, container, false);
  }
  if (!_spec) {
    [_children removeAllObjects];
    return;
  }
  [self mountBar:views bounds:container.bounds];
  // any change to a child layer remounts its container, so a scrolling tab screen
  // arrives here every frame; the tabs depend only on the spec, children and bounds.
  if (_spec == _mountedSpec &&
      CGRectEqualToRect(container.bounds, _mountedBounds) && [_children isEqualToArray:_mountedChildren] &&
      (!_accessoryNode || [views viewForNode:_accessoryNode] == _accessoryContent)) {
    [_children removeAllObjects];
    return;
  }
  const auto previousSpec = std::exchange(_mountedSpec, _spec);
  _mountedChildren = [_children copy];
  _mountedBounds = container.bounds;
  if (!CGRectEqualToRect(_controller.view.frame, container.bounds)) _controller.view.frame = container.bounds;
  const auto& spec = *_spec;
  const UITabBarControllerMode nextMode = spec.mode == 2 ? UITabBarControllerModeTabSidebar
    : spec.mode == 1 ? UITabBarControllerModeTabBar : UITabBarControllerModeAutomatic;
  if (_controller.mode != nextMode) _controller.mode = nextMode;
  if (@available(iOS 27.0, *)) {
    const UITabBarControllerSidebarPlacement nextPlacement =
      spec.sidebarPlacement == 1 ? UITabBarControllerSidebarPlacementSidebar
      : spec.sidebarPlacement == 2 ? UITabBarControllerSidebarPlacementTabBar
      : UITabBarControllerSidebarPlacementAutomatic;
    if (_controller.sidebar.preferredPlacement != nextPlacement)
      _controller.sidebar.preferredPlacement = nextPlacement;
  }
  NSString* customizationIdentifier = PeachRecordString(spec.customizationIdentifier);
  if (customizationIdentifier != _controller.customizationIdentifier &&
      ![customizationIdentifier isEqualToString:_controller.customizationIdentifier])
    _controller.customizationIdentifier = customizationIdentifier;
  NSMutableArray<PeachTabScreenController*>* ordered = [NSMutableArray array];
  NSMutableDictionary<NSNumber*, PeachTabScreenController*>* retained = [NSMutableDictionary dictionary];
  NSNumber* accessoryKey = nil;
  for (NSNumber* node in _children) {
    if (spec.accessory == double(node.unsignedLongLongValue)) {
      accessoryKey = node;
      continue;
    }
    const auto found = std::find_if(spec.screens.begin(), spec.screens.end(),
      [&](const auto& screen) { return screen.node == double(node.unsignedLongLongValue); });
    const peach_container::TabScreen* screenSpec = found == spec.screens.end() ? nullptr : &*found;
    PeachTabScreenController* screen = _screens[node];
    if (!screenSpec || screenSpec->key.empty()) {
      // preserve an already-mounted tab screen when a transient spec omits it, and never wrap
      // an unrecognized child into a tab controller with a nil screenKey.
      if (screen && screen.screenKey.length) {
        [ordered addObject:screen];
        retained[node] = screen;
      }
      continue;
    }
    if (!screen) {
      screen = [PeachTabScreenController new];
      screen.owner = self;
      screen.view = PeachTakeControllerView(views, node.unsignedLongLongValue);
    }
    screen.screenKey = PeachRecordString(screenSpec->key);
    if (!screen->configured || screen->spec != *screenSpec) {
      screen->spec = *screenSpec;
      screen->configured = true;
      [self configureItem:screen];
    }
    if (screenSpec->iconNode) {
      UIImage* icon = PeachTabIconImage(views, screenSpec->iconNode);
      screen.tabBarItem.image = icon;
      screen.tabBarItem.selectedImage = PeachTabIconImage(views, screenSpec->selectedIconNode) ?: icon;
    }
    [ordered addObject:screen];
    retained[node] = screen;
  }
  [_children removeAllObjects];
  _screens = retained;
  _accessoryNode = accessoryKey.unsignedLongLongValue;
  _usesNativeTabItems |= customizationIdentifier != nil || spec.compactTabIdentifiers.has_value();
  for (PeachTabScreenController* screen in ordered)
    _usesNativeTabItems |= screen->spec.group || screen->spec.placement || screen->spec.allowsHiding;
  if (@available(iOS 27.0, *)) _usesNativeTabItems |= spec.prominentScreenKey.has_value();
  if (@available(iOS 26.1, *)) {
    for (PeachTabScreenController* screen in ordered)
      _usesNativeTabItems |= screen->spec.search;
  }
  const BOOL applyingSelection = _controller.applying;
  _controller.applying = YES;
  if (_usesNativeTabItems) {
    UITab* selected = _controller.selectedTab;
    _updatingTabItems = YES;
    NSArray<UITab*>* items = [self nativeItemsForScreens:ordered];
    if (![_controller.tabs isEqualToArray:items]) {
      [_controller setTabs:items animated:_controller.tabs.count > 0];
      if (selected && [_controller tabForIdentifier:selected.identifier] == selected)
        _controller.selectedTab = selected;
    }
    NSMutableArray<NSString*>* compact = spec.compactTabIdentifiers ? [NSMutableArray array] : nil;
    if (spec.compactTabIdentifiers)
      for (const auto& key : *spec.compactTabIdentifiers) [compact addObject:PeachRecordString(key)];
    if (compact != _controller.compactTabIdentifiers && ![compact isEqualToArray:_controller.compactTabIdentifiers])
      _controller.compactTabIdentifiers = compact;
    if (@available(iOS 27.0, *)) {
      NSString* preferred = PeachRecordString(spec.prominentScreenKey);
      if (preferred != _controller.prominentTabIdentifier &&
          ![preferred isEqualToString:_controller.prominentTabIdentifier])
        _controller.prominentTabIdentifier = preferred;
    }
    _updatingTabItems = NO;
  } else if (![_controller.viewControllers isEqualToArray:ordered]) {
    [_controller setViewControllers:ordered animated:_controller.viewControllers.count > 0];
  }
  _controller.applying = applyingSelection;
  // UIView.tintColor never returns nil, so comparing against it re-triggers a full-tree visitor
  // on every mount whenever no custom tint is authored.
  const bool tintChanged = !previousSpec ? bool(spec.tint) : previousSpec->tint != spec.tint;
  if (tintChanged) {
    UIColor* tint = PeachRecordColor(spec.tint);
    _controller.tabBar.tintColor = tint;
    _controller.view.tintColor = tint;
  }
  UIColor* background = PeachRecordColor(spec.background);
  if (!sameTabValue(_controller.view.backgroundColor, background)) _controller.view.backgroundColor = background;
  const UISemanticContentAttribute nextDirection = spec.layoutDirection == 2
    ? UISemanticContentAttributeForceRightToLeft
    : spec.layoutDirection == 1 ? UISemanticContentAttributeForceLeftToRight : UISemanticContentAttributeUnspecified;
  if (_layoutDirection != nextDirection) {
    _layoutDirection = nextDirection;
    [self followDocumentDirection];
  }
  const UIUserInterfaceStyle nextStyle = spec.colorScheme == 2 ? UIUserInterfaceStyleDark
    : spec.colorScheme == 1 ? UIUserInterfaceStyleLight : UIUserInterfaceStyleUnspecified;
  if (_controller.overrideUserInterfaceStyle != nextStyle) _controller.overrideUserInterfaceStyle = nextStyle;
  if (@available(iOS 26.0, *)) {
    const UITabBarMinimizeBehavior nextMinimize = spec.minimize == 1 ? UITabBarMinimizeBehaviorOnScrollDown
      : spec.minimize == 2 ? UITabBarMinimizeBehaviorOnScrollUp
      : spec.minimize == 3 ? UITabBarMinimizeBehaviorNever : UITabBarMinimizeBehaviorAutomatic;
    if (_controller.tabBarMinimizeBehavior != nextMinimize) _controller.tabBarMinimizeBehavior = nextMinimize;
    UIView* content = accessoryKey ? [views viewForNode:accessoryKey.unsignedLongLongValue] : nil;
    if (content != _accessoryContent) {
      _accessoryContent = content;
      if (content) {
        PeachTabAccessoryView* wrapper = [PeachTabAccessoryView new];
        content.frame = wrapper.bounds;
        content.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        [wrapper addSubview:content];
        __weak PeachTabs* weakSelf = self;
        [wrapper registerForTraitChanges:@[UITraitTabAccessoryEnvironment.class]
          withHandler:^(__kindof id<UITraitEnvironment> environment, UITraitCollection*) {
            PeachTabs* tabs = weakSelf;
            if (!tabs || !tabs->_emit) return;
            const BOOL inlineAccessory = environment.traitCollection.tabAccessoryEnvironment == UITabAccessoryEnvironmentInline;
            tabs->_emit(@"tabAccessoryEnvironment", @{@"environment": inlineAccessory ? @"inline" : @"regular"});
          }];
        _accessory = [[UITabAccessory alloc] initWithContentView:wrapper];
      } else {
        _accessory = nil;
      }
    }
  }
  const std::pair<std::string, double> request{spec.requestKey, spec.requestBase};
  if (request != _request && ordered.count && !request.first.empty() &&
      [self screenForKey:PeachRecordString(request.first)]) {
    _request = request;
    [self apply:request];
  }
  [self updateTabBarVisibility];
}

// uikit honors hidesBottomBarWhenPushed only for a navigation controller that is the tab's own
// controller; a tab screen holds its stack as a child, so the tab applies the same rule
static BOOL PeachStackHidesBottomBar(NSArray<UIViewController*>* controllers) {
  for (UIViewController* controller in controllers)
    if (controller.hidesBottomBarWhenPushed) return YES;
  return NO;
}

// as uikit does for a tab's own stack, the bar hides before a push slides in and
// returns as a pop starts.
- (void)prepareStack:(UINavigationController*)navigation controllers:(NSArray<UIViewController*>*)controllers {
  if (navigation.parentViewController != [self selectedController] || !navigation.viewIfLoaded.window) return;
  [self updateTabBarVisibilityForStack:navigation controllers:controllers animated:NO];
}

// a bar returns as a pop starts and hides again if the pop is cancelled. as ios 26 does, it shows
// over both screens; an attached one slides in with the revealed screen, under the leaving one.
- (void)prepareStack:(UINavigationController*)navigation popping:(id<UIViewControllerTransitionCoordinator>)transition {
  const BOOL wasHidden = [self barHidden];
  [self prepareStack:navigation controllers:navigation.viewControllers];
  PeachTabScreenController* selected = [self selectedController];
  UIView* bars = _barSlot ?: _controller.tabBar;
  while (bars.superview && bars.superview != _controller.view) bars = bars.superview;
  const BOOL slides = wasHidden && ![self barHidden] && bars.superview && selected &&
    selected->spec.hiddenTransition == peach_container::TabHiddenTransition::attached;
  const CGFloat direction =
    navigation.view.effectiveUserInterfaceLayoutDirection == UIUserInterfaceLayoutDirectionRightToLeft ? -1 : 1;
  // both stack animators move the revealed screen in from 30% of the width.
  const CGFloat parallax = 0.3 * bars.bounds.size.width;
  UIView* mask = slides ? [[UIView alloc] initWithFrame:bars.bounds] : nil;
  mask.backgroundColor = UIColor.blackColor;
  __weak PeachTabs* weakSelf = self;
  __weak UINavigationController* weakNavigation = navigation;
  [transition animateAlongsideTransition:^(id<UIViewControllerTransitionCoordinatorContext>) {
    if (!slides) return;
    const CGRect bounds = bars.bounds;
    [UIView performWithoutAnimation:^{
      bars.transform = CGAffineTransformMakeTranslation(-direction * parallax, 0);
      mask.frame = CGRectMake(direction > 0 ? 0 : bounds.size.width - parallax, 0, parallax, bounds.size.height);
      bars.maskView = mask;
    }];
    bars.transform = CGAffineTransformIdentity;
    mask.frame = bounds;
  } completion:^(id<UIViewControllerTransitionCoordinatorContext> context) {
    if (slides) {
      bars.maskView = nil;
      bars.transform = CGAffineTransformIdentity;
    }
    if (context.isCancelled && weakNavigation) [weakSelf prepareStack:weakNavigation controllers:weakNavigation.viewControllers];
  }];
}

- (BOOL)barHidden { return _barSlot ? _barSlot.hidden : _controller.tabBarHidden; }

// how much of a page the visible bar covers, home indicator included. javascript knows which
// pages hide the bar, so a hidden one reports nothing and keeps its height for its return.
- (void)reportBarHeight {
  PeachTabScreenController* selected = [self selectedController];
  UIWindow* window = selected.viewIfLoaded.window;
  if (!window || !_emit || [self barHidden]) return;
  CGFloat height = _barSlot ? _barSlot.bounds.size.height : selected.view.safeAreaInsets.bottom;
  if (!_barSlot && height <= window.safeAreaInsets.bottom) {
    // an iphone's bar is always at the bottom, so its inset has yet to arrive
    if (_controller.traitCollection.userInterfaceIdiom == UIUserInterfaceIdiomPhone) return;
    height = 0;
  }
  if (height == _reportedBarHeight) return;
  _reportedBarHeight = height;
  _emit(@"tabBarHeight", @{@"height": @(height)});
}

// a layout's own bar sits where the system bar would; it stays in front of the tab content
- (void)mountBar:(id<PeachViewLookup>)views bounds:(CGRect)bounds {
  const peach_node node = _spec->bar ? static_cast<peach_node>(*_spec->bar) : 0;
  UIView* content = node ? [views viewForNode:node] : nil;
  if (!content) {
    [_barSlot removeFromSuperview];
    _barSlot = nil;
    _barContent = nil;
    return;
  }
  if (!_barSlot) {
    _barSlot = [PeachTabBarSlot new];
    _barSlot.hidden = YES;
  }
  if (content.superview != _barSlot) [_barSlot addSubview:content];
  _barContent = content;
  if (_barSlot.superview != _controller.view) [_controller.view addSubview:_barSlot];
  else if (_controller.view.subviews.lastObject != _barSlot) [_controller.view bringSubviewToFront:_barSlot];
  const CGFloat height = [views layoutSizeForNode:node].height;
  const CGRect frame = CGRectMake(0, bounds.size.height - height, bounds.size.width, height);
  if (!CGRectEqualToRect(_barSlot.frame, frame)) {
    // an attached slide moves the slot by its transform, so its frame is set without one
    const CGAffineTransform transform = _barSlot.transform;
    _barSlot.transform = CGAffineTransformIdentity;
    _barSlot.frame = frame;
    _barSlot.transform = transform;
    content.frame = _barSlot.bounds;
    [self reportBarHeight];
    [self insetScreensForBar:nil controllers:nil];
  }
}

// as uikit insets a tab's screens for its bar: every screen below and including the first one
// that hides the bar lays out clear of it
- (void)insetScreensForBar:(UINavigationController*)incoming controllers:(NSArray<UIViewController*>*)controllers {
  const CGFloat inset = MAX(0, _barSlot.bounds.size.height - _controller.view.safeAreaInsets.bottom);
  for (PeachTabScreenController* screen in _screens.allValues) {
    const peach_container::TabScreen* options = screen->configured ? &screen->spec : nullptr;
    const bool tabHidden = (options && options->tabBarHidden ? options->tabBarHidden : _spec->tabBarHidden).value_or(false);
    for (UIViewController* child in screen.childViewControllers) {
      if (![child isKindOfClass:UINavigationController.class]) continue;
      BOOL hides = tabHidden;
      UINavigationController* navigation = static_cast<UINavigationController*>(child);
      for (UIViewController* controller in navigation == incoming ? controllers : navigation.viewControllers) {
        hides |= controller.hidesBottomBarWhenPushed;
        UIEdgeInsets insets = controller.additionalSafeAreaInsets;
        insets.bottom = hides ? 0 : inset;
        if (!UIEdgeInsetsEqualToEdgeInsets(insets, controller.additionalSafeAreaInsets))
          controller.additionalSafeAreaInsets = insets;
      }
    }
  }
}

- (void)stackDidShow:(UINavigationController*)navigation {
  if (navigation.parentViewController != [self selectedController]) return;
  __weak PeachTabs* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf updateTabBarVisibility]; });
}

- (void)updateTabBarVisibility {
  [self updateTabBarVisibilityForStack:nil controllers:nil animated:YES];
}

- (void)updateTabBarVisibilityForStack:(UINavigationController*)incoming
                         controllers:(NSArray<UIViewController*>*)controllers
                            animated:(BOOL)allowAnimation {
  if (_updatingTabBarVisibility || !_spec) return;
  PeachTabScreenController* selected = [self selectedController];
  const peach_container::TabScreen* options = selected ? &selected->spec : nullptr;
  std::optional<bool> requested = options && options->tabBarHidden ? options->tabBarHidden : _spec->tabBarHidden;
  for (UIViewController* child in selected.childViewControllers) {
    if (![child isKindOfClass:UINavigationController.class]) continue;
    UINavigationController* navigation = static_cast<UINavigationController*>(child);
    if (navigation != incoming) {
      // resizing the tab host from inside a child push or pop reenters its layout
      // before uikit has positioned the transitioning cards.
      id<UIViewControllerTransitionCoordinator> transition = navigation.transitionCoordinator;
      if (transition.isAnimated &&
          ([transition viewControllerForKey:UITransitionContextToViewControllerKey].navigationController == navigation ||
           [transition viewControllerForKey:UITransitionContextFromViewControllerKey].navigationController == navigation))
        return;
    }
    if (PeachStackHidesBottomBar(navigation == incoming ? controllers : navigation.viewControllers)) requested = true;
  }
  const BOOL previouslyApplied = _appliesTabBarVisibility;
  _appliesTabBarVisibility = requested.has_value();
  const BOOL hidden = requested.value_or(false);
  const bool animation = options && options->tabBarHiddenAnimationEnabled ? *options->tabBarHiddenAnimationEnabled
    : _spec->tabBarHiddenAnimationEnabled;
  const BOOL animate = allowAnimation && !incoming && animation && _controller.tabBar.window != nil;
  _updatingTabBarVisibility = YES;
  if (_barSlot) {
    if (!_controller.tabBarHidden) [_controller setTabBarHidden:YES animated:NO];
    _barSlot.hidden = hidden;
    [self reportBarHeight];
    [self insetScreensForBar:incoming controllers:controllers];
  } else if (requested || previouslyApplied || !_spec->nativeDefaults) {
    if (_controller.tabBarHidden != hidden)
      [_controller setTabBarHidden:hidden animated:animate];
  }
  if (@available(iOS 26.0, *)) {
    // the layout's own bar replaces the system bar and the accessory it carries
    const BOOL showAccessory = !_barSlot && !hidden && (!options || options->hasBottomAccessory.value_or(true));
    UITabAccessory* desired = showAccessory ? _accessory : nil;
    if (_controller.bottomAccessory != desired) {
      if (animate) {
        [_controller setBottomAccessory:desired animated:YES];
      } else {
        // settle the glass items without inheriting the tab selection's animation.
        [UIView performWithoutAnimation:^{
          [self->_controller setBottomAccessory:desired animated:NO];
          [self->_controller.tabBar layoutIfNeeded];
        }];
      }
    }
  }
  _updatingTabBarVisibility = NO;
}

- (NSArray<UITab*>*)nativeItemsForScreens:(NSArray<PeachTabScreenController*>*)screens {
  NSMutableDictionary<NSString*, PeachTabScreenController*>* byKey = [NSMutableDictionary dictionary];
  NSMutableSet<NSString*>* descendants = [NSMutableSet set];
  for (PeachTabScreenController* screen in screens)
    if (screen.screenKey.length) byKey[screen.screenKey] = screen;
  for (PeachTabScreenController* screen in screens)
    for (const auto& child : screen->spec.group ? screen->spec.group->children : std::vector<std::string>{}) {
      NSString* key = PeachRecordString(child);
      if (!byKey[key]) continue;
      if ([descendants containsObject:key])
        [NSException raise:NSInvalidArgumentException format:@"tab %@ belongs to more than one group", key];
      [descendants addObject:key];
    }
  NSMutableArray<UITab*>* items = [NSMutableArray arrayWithCapacity:screens.count];
  const UITabPlacement defaultPlacement = _spec->nativeDefaults ||
    descendants.count || _spec->customizationIdentifier
    ? UITabPlacementAutomatic : UITabPlacementFixed;
  NSUInteger built = 0;
  for (PeachTabScreenController* screen in screens)
    if (screen.screenKey.length && ![descendants containsObject:screen.screenKey])
      [items addObject:[self tabForScreen:screen screens:byKey defaultPlacement:defaultPlacement built:&built]];
  if (built != screens.count)
    [NSException raise:NSInvalidArgumentException format:@"tab groups cannot contain a cycle"];
  return items;
}

- (UITab*)tabForScreen:(PeachTabScreenController*)screen
               screens:(NSDictionary<NSString*, PeachTabScreenController*>*)screens
      defaultPlacement:(UITabPlacement)defaultPlacement
                 built:(NSUInteger*)built {
  (*built)++;
  const BOOL search = screen->spec.search;
  const auto& group = screen->spec.group;
  if (search && group)
    [NSException raise:NSInvalidArgumentException format:@"search tab %@ cannot own a group", screen.screenKey];
  UITab* tab = screen.nativeTab;
  NSAssert(!tab || search == [tab isKindOfClass:UISearchTab.class], @"search tab role cannot change after mounting");
  if (group.has_value() != [tab isKindOfClass:UITabGroup.class]) tab = nil;
  if (!tab) {
    __weak PeachTabScreenController* weakScreen = screen;
    UIViewController* (^provider)(UITab*) = ^UIViewController*(UITab*) { return weakScreen; };
    if (group) {
      UITabGroup* item = [[UITabGroup alloc] initWithTitle:screen.tabBarItem.title ?: @""
        image:screen.tabBarItem.image identifier:screen.screenKey children:@[] viewControllerProvider:provider];
      UINavigationController* navigation = [UINavigationController new];
      [navigation setNavigationBarHidden:YES animated:NO];
      item.managingNavigationController = navigation;
      tab = item;
    } else if (search) {
      tab = [[UISearchTab alloc] initWithViewControllerProvider:provider];
    } else {
      tab = [[UITab alloc] initWithTitle:screen.tabBarItem.title ?: @"" image:screen.tabBarItem.image
          identifier:screen.screenKey viewControllerProvider:provider];
    }
    screen.nativeTab = tab;
  }
  if (group) {
    UITabGroup* item = static_cast<UITabGroup*>(tab);
    NSMutableArray<UITab*>* children = [NSMutableArray array];
    for (const auto& key : group->children)
      if (PeachTabScreenController* child = screens[PeachRecordString(key)])
        [children addObject:[self tabForScreen:child screens:screens defaultPlacement:defaultPlacement built:built]];
    if (![item.children isEqualToArray:children]) item.children = children;
    const BOOL allowsReordering = group->allowsReordering;
    if (item.allowsReordering != allowsReordering) item.allowsReordering = allowsReordering;
    NSString* appearance = PeachRecordString(group->sidebarAppearance);
    const UITabGroupSidebarAppearance nextSidebarAppearance =
      [appearance isEqualToString:@"rootSection"] ? UITabGroupSidebarAppearanceRootSection
      : [appearance isEqualToString:@"inline"] ? UITabGroupSidebarAppearanceInline : UITabGroupSidebarAppearanceAutomatic;
    if (item.sidebarAppearance != nextSidebarAppearance) item.sidebarAppearance = nextSidebarAppearance;
  }
  static NSDictionary<NSString*, NSNumber*>* const placements = @{@"automatic": @(UITabPlacementAutomatic),
    @"default": @(UITabPlacementDefault), @"optional": @(UITabPlacementOptional), @"movable": @(UITabPlacementMovable),
    @"pinned": @(UITabPlacementPinned), @"fixed": @(UITabPlacementFixed), @"sidebarOnly": @(UITabPlacementSidebarOnly)};
  NSString* placement = PeachRecordString(screen->spec.placement);
  if (placement || !search) {
    const UITabPlacement nextPlacement = placement ? static_cast<UITabPlacement>(placements[placement].integerValue)
      : group ? UITabPlacementAutomatic : defaultPlacement;
    if (tab.preferredPlacement != nextPlacement) tab.preferredPlacement = nextPlacement;
  }
  const BOOL allowsHiding = screen->spec.allowsHiding.value_or(false);
  if (tab.allowsHiding != allowsHiding) tab.allowsHiding = allowsHiding;
  UITabBarItem* item = screen.tabBarItem;
  if (!search || item.title) {
    NSString* nextTitle = item.title ?: @"";
    if (!sameTabValue(tab.title, nextTitle)) tab.title = nextTitle;
  }
  if (!search || item.image) {
    if (tab.image != item.image) tab.image = item.image;
  }
  if (!sameTabValue(tab.badgeValue, item.badgeValue)) tab.badgeValue = item.badgeValue;
  if (!sameTabValue(tab.accessibilityIdentifier, item.accessibilityIdentifier))
    tab.accessibilityIdentifier = item.accessibilityIdentifier;
  if (@available(iOS 26.1, *)) {
    if (tab.selectedImage != item.selectedImage) tab.selectedImage = item.selectedImage;
  }
  if (@available(iOS 26.0, *)) {
    if (search) {
      UISearchTab* searchTab = static_cast<UISearchTab*>(tab);
      const BOOL autofocus = screen->spec.searchAutoFocus;
      if (searchTab.automaticallyActivatesSearch != autofocus) searchTab.automaticallyActivatesSearch = autofocus;
    }
  }
  return tab;
}

- (void)configureItem:(PeachTabScreenController*)screen {
  const auto& spec = screen->spec;
  UITabBarItem* item = screen.tabBarItem;
  const bool systemChanged = !(screen->appliedSystemItem == spec.systemItem);
  if (systemChanged) {
    screen->appliedSystemItem = spec.systemItem;
    NSString* system = PeachRecordString(spec.systemItem);
    const BOOL hasSystem = system && ![system isEqualToString:@"none"];
    screen.cachedSystemTab = hasSystem ? [[UITabBarItem alloc] initWithTabBarSystemItem:systemItem(system) tag:0] : nil;
  }
  UITabBarItem* systemTab = screen.cachedSystemTab;
  NSString* nextTitle = spec.title ? PeachRecordString(spec.title) : systemTab.title;
  if (!sameTabValue(item.title, nextTitle)) item.title = nextTitle;
  NSString* nextBadge = PeachRecordString(spec.badge);
  if (!sameTabValue(item.badgeValue, nextBadge)) item.badgeValue = nextBadge;
  NSString* nextIdentifier = PeachRecordString(spec.testID);
  if (!sameTabValue(item.accessibilityIdentifier, nextIdentifier)) item.accessibilityIdentifier = nextIdentifier;
  NSString* nextLabel = PeachRecordString(spec.label);
  if (!sameTabValue(item.accessibilityLabel, nextLabel)) item.accessibilityLabel = nextLabel;
  if (!(screen->appliedStandardAppearance == spec.standardAppearance)) {
    screen->appliedStandardAppearance = spec.standardAppearance;
    item.standardAppearance = tabBarAppearance(spec.standardAppearance);
    // ios 26 liquid glass tab bars read badge styling from the item itself rather than standardAppearance.
    const auto& stacked = spec.standardAppearance ? spec.standardAppearance->stacked : std::nullopt;
    const auto& normalState = stacked ? stacked->normal : std::nullopt;
    const auto& selectedState = stacked ? stacked->selected : std::nullopt;
    UIColor* badgeColor = normalState ? PeachRecordColor(normalState->tabBarItemBadgeBackgroundColor) : nil;
    if (!sameTabValue(item.badgeColor, badgeColor)) item.badgeColor = badgeColor;
    UIColor* normalBadgeText = normalState ? PeachRecordColor(normalState->tabBarItemBadgeTextColor) : nil;
    UIColor* selectedBadgeText = (selectedState ? PeachRecordColor(selectedState->tabBarItemBadgeTextColor) : nil) ?: normalBadgeText;
    [item setBadgeTextAttributes:normalBadgeText ? @{NSForegroundColorAttributeName: normalBadgeText} : nil
                        forState:UIControlStateNormal];
    [item setBadgeTextAttributes:selectedBadgeText ? @{NSForegroundColorAttributeName: selectedBadgeText} : nil
                        forState:UIControlStateSelected];
  }
  if (!(screen->appliedScrollEdgeAppearance == spec.scrollEdgeAppearance)) {
    screen->appliedScrollEdgeAppearance = spec.scrollEdgeAppearance;
    item.scrollEdgeAppearance = tabBarAppearance(spec.scrollEdgeAppearance);
  }
  __weak PeachTabScreenController* weakScreen = screen;
  if (systemChanged || !(screen->appliedNormalIcon == spec.icon)) {
    screen->appliedNormalIcon = spec.icon;
    const auto normal = spec.icon;
    UIImage* nextImage = normal ? PeachRecordBarImage(*normal, screen, ^(UIImage* image) {
          PeachTabScreenController* current = weakScreen;
          if (current && current->appliedNormalIcon == normal) {
            current.tabBarItem.image = image;
            current.nativeTab.image = image;
          }
        }) : systemTab.image;
    if (item.image != nextImage) item.image = nextImage;
  }
  if (systemChanged || !(screen->appliedSelectedIcon == spec.selectedIcon)) {
    screen->appliedSelectedIcon = spec.selectedIcon;
    const auto selected = spec.selectedIcon;
    UIImage* nextSelected = selected ? PeachRecordBarImage(*selected, screen, ^(UIImage* image) {
          PeachTabScreenController* current = weakScreen;
          if (current && current->appliedSelectedIcon == selected) {
            current.tabBarItem.selectedImage = image;
            if (@available(iOS 26.1, *)) current.nativeTab.selectedImage = image;
          }
        }) : systemTab.selectedImage;
    if (item.selectedImage != nextSelected) item.selectedImage = nextSelected;
  }
  const UIUserInterfaceStyle nextStyle = spec.style == peach_container::TabStyle::dark ? UIUserInterfaceStyleDark
    : spec.style == peach_container::TabStyle::light ? UIUserInterfaceStyleLight : UIUserInterfaceStyleUnspecified;
  if (screen.overrideUserInterfaceStyle != nextStyle) screen.overrideUserInterfaceStyle = nextStyle;
}

- (PeachTabScreenController*)screenForKey:(NSString*)key {
  for (PeachTabScreenController* screen in _screens.allValues)
    if ([screen.screenKey isEqualToString:key]) return screen;
  return nil;
}

- (PeachTabScreenController*)selectedController {
  UIViewController* selected = _usesNativeTabItems ? _controller.selectedTab.viewController : _controller.selectedViewController;
  if (![selected isKindOfClass:PeachTabScreenController.class]) return nil;
  return static_cast<PeachTabScreenController*>(selected);
}

- (void)progress:(NSString*)key origin:(NSString*)origin {
  _provenance = _hasState ? _provenance + 1 : 0;
  _hasState = YES;
  _selectedKey = key;
  if (![origin isEqualToString:@"programmatic-js"]) { _uiProvenance = _provenance; _hasUIState = YES; }
}

- (NSDictionary*)selection:(NSString*)origin repeated:(BOOL)repeated effect:(BOOL)effect {
  return @{@"selectedScreenKey": _selectedKey, @"provenance": @(_provenance), @"isRepeated": @(repeated),
    @"hasTriggeredSpecialEffect": @(effect), @"actionOrigin": origin};
}

- (void)emitSelection:(NSString*)origin repeated:(BOOL)repeated effect:(BOOL)effect {
  if (_emit && _selectedKey.length && origin.length)
    _emit(@"tabSelected", [self selection:origin repeated:repeated effect:effect]);
}

- (void)reject:(const std::pair<std::string, double>&)request reason:(NSString*)reason {
  if (!_emit) return;
  NSString* rejectedKey = PeachRecordString(request.first) ?: @"";
  NSNumber* rejectedBase = @(request.second);
  _emit(@"tabSelectionRejected", @{@"selectedScreenKey": _selectedKey ?: @"", @"provenance": @(_provenance),
    @"rejectedScreenKey": rejectedKey, @"rejectedBaseProvenance": rejectedBase, @"rejectionReason": reason ?: @""});
}

- (void)ensureSelectedTabLaidOut:(PeachTabScreenController*)screen {
  if (!_controller.viewIfLoaded.window || !screen) return;
  const BOOL firstLayout = !screen.hasLaidOutInWindow;
  BOOL needsLayout = firstLayout || !screen.viewIfLoaded.window;
  if (!needsLayout) {
    for (UIViewController* child in screen.childViewControllers) {
      if (![child isKindOfClass:UINavigationController.class]) continue;
      UIViewController* top = static_cast<UINavigationController*>(child).topViewController;
      if (top && !top.viewIfLoaded.window) {
        needsLayout = YES;
        break;
      }
    }
  }
  if (!needsLayout) return;
  BOOL allTopAttached = NO;
  {
    PeachDisableActionsScope noActions;
    [_controller.view setNeedsLayout];
    [_controller.view layoutIfNeeded];
    if (screen.viewIfLoaded.window) {
      // avoid forcing redundant full-tree relayouts once a tab has settled; only
      // flush layout still dirtied by attachment or safe-area updates.
      if (firstLayout) [screen.view setNeedsLayout];
      [screen.view layoutIfNeeded];
    }
    allTopAttached = screen.viewIfLoaded.window != nil;
    for (UIViewController* child in screen.childViewControllers) {
      if (![child isKindOfClass:UINavigationController.class]) continue;
      UINavigationController* navigation = static_cast<UINavigationController*>(child);
      if (navigation.viewIfLoaded.window) {
        if (firstLayout) [navigation.view setNeedsLayout];
        [navigation.view layoutIfNeeded];
      }
      if (navigation.topViewController && !navigation.topViewController.viewIfLoaded.window) allTopAttached = NO;
    }
  }
  if (allTopAttached) screen.hasLaidOutInWindow = YES;
}

- (void)finishProgrammaticSelection:(const std::pair<std::string, double>&)request cancelled:(BOOL)cancelled {
  _controller.applying = NO;
  if (cancelled) return [self reject:request reason:@"cancelled"];
  NSString* key = PeachRecordString(request.first);
  if (!key.length) return;
  [self progress:key origin:@"programmatic-js"];
  [self updateTabBarVisibilityForStack:nil controllers:nil animated:NO];
  [self ensureSelectedTabLaidOut:[self selectedController]];
  [self emitSelection:@"programmatic-js" repeated:NO effect:NO];
}

- (void)apply:(const std::pair<std::string, double>&)request {
  NSString* key = PeachRecordString(request.first);
  PeachTabScreenController* target = key.length ? [self screenForKey:key] : nil;
  if (!target) return;
  if (_spec->rejectStale && _hasState && _hasUIState && int(request.second) < _uiProvenance)
    return [self reject:request reason:@"stale"];
  PeachTabScreenController* selected = [self selectedController];
  if (_hasState && selected == target) return [self reject:request reason:@"repeated"];
  _controller.applying = YES;
  if (selected != target) {
    if (_usesNativeTabItems) {
      _updatingTabItems = YES;
      _controller.selectedTab = target.nativeTab;
      _updatingTabItems = NO;
    } else _controller.selectedViewController = target;
  }
  if (_hasState && _transitionDelegate) {
    id<UIViewControllerTransitionCoordinator> transition = _controller.transitionCoordinator ?: target.transitionCoordinator;
    __weak PeachTabs* weakSelf = self;
    const auto pending = request;
    if ([transition animateAlongsideTransition:nil
      completion:^(id<UIViewControllerTransitionCoordinatorContext> context) {
        [weakSelf finishProgrammaticSelection:pending cancelled:context.isCancelled];
      }]) return;
  }
  [self finishProgrammaticSelection:request cancelled:NO];
}

- (void)reconcile {
  PeachTabScreenController* selected = [self selectedController];
  if (!_hasState || !selected.screenKey.length || [selected.screenKey isEqualToString:_selectedKey]) return;
  [self progress:selected.screenKey origin:@"implicit"];
  [self updateTabBarVisibilityForStack:nil controllers:nil animated:NO];
  [self ensureSelectedTabLaidOut:selected];
  [self emitSelection:@"implicit" repeated:NO effect:NO];
}

- (BOOL)repeatSpecialEffect:(PeachTabScreenController*)screen {
  UIViewController* active = screen;
  for (UIViewController* child in screen.childViewControllers) {
    if ([child isKindOfClass:UINavigationController.class]) {
      UINavigationController* navigation = static_cast<UINavigationController*>(child);
      if (screen->spec.popToRoot && navigation.viewControllers.count > 1) {
        if ([navigation.delegate isKindOfClass:PeachNavigation.class])
          return [static_cast<PeachNavigation*>(navigation.delegate) popToRootFromTab];
        [navigation popToRootViewControllerAnimated:YES];
        return YES;
      }
      active = navigation.topViewController ?: screen;
      break;
    }
  }
  if (!screen->spec.scrollToTop) return NO;
  UIScrollView* registered = [active contentScrollViewForEdge:NSDirectionalRectEdgeTop];
  NSMutableArray<UIView*>* queue = [NSMutableArray arrayWithObject:registered ?: active.view];
  while (queue.count) {
    UIView* view = queue.firstObject;
    [queue removeObjectAtIndex:0];
    if ([view isKindOfClass:UIScrollView.class] && ![view isKindOfClass:UITextView.class]) {
      UIScrollView* scroll = static_cast<UIScrollView*>(view);
      if (!scroll.scrollsToTop || scroll.hidden || !scroll.window) continue;
      const CGPoint top = CGPointMake(scroll.contentOffset.x, -scroll.adjustedContentInset.top);
      if (CGPointEqualToPoint(scroll.contentOffset, top)) return NO;
      [scroll setContentOffset:top animated:YES];
      return YES;
    }
    [queue addObjectsFromArray:view.subviews];
  }
  return NO;
}

- (BOOL)tabBarController:(UITabBarController*)tabs shouldSelectViewController:(UIViewController*)controller {
  return _usesNativeTabItems || [self shouldSelectController:controller];
}

- (BOOL)shouldSelectController:(UIViewController*)controller {
  if (![controller isKindOfClass:PeachTabScreenController.class]) return YES;
  PeachTabScreenController* screen = static_cast<PeachTabScreenController*>(controller);
  if (screen->spec.prevent) {
    if (_emit && screen.screenKey.length) _emit(@"tabSelectionPrevented", @{@"selectedScreenKey": _selectedKey ?: @"",
      @"provenance": @(_provenance), @"preventedScreenKey": screen.screenKey});
    return NO;
  }
  if (!screen.screenKey.length) return YES;
  if (controller == [self selectedController]) {
    if (screen->spec.customReselect) {
      [self progress:screen.screenKey origin:@"user"];
      const BOOL effect = [self repeatSpecialEffect:screen];
      [self emitSelection:@"user" repeated:YES effect:effect];
      return NO;
    }
    for (UIViewController* child in screen.childViewControllers) {
      if (![child isKindOfClass:UINavigationController.class]) continue;
      id delegate = ((UINavigationController*)child).delegate;
      if ([delegate isKindOfClass:PeachNavigation.class] && [(PeachNavigation*)delegate blocksTabReselect]) {
        [self progress:screen.screenKey origin:@"user"];
        [(PeachNavigation*)delegate popToRootFromTab];
        [self emitSelection:@"user" repeated:YES effect:NO];
        return NO;
      }
    }
  }
  _controller.applying = YES;
  return YES;
}

- (void)finishUserSelection:(PeachTabScreenController*)screen cancelled:(BOOL)cancelled {
  _controller.applying = NO;
  if (cancelled || !screen.screenKey.length) return;
  [self progress:screen.screenKey origin:@"user"];
  [self updateTabBarVisibilityForStack:nil controllers:nil animated:NO];
  [self ensureSelectedTabLaidOut:screen];
  // a screen still waiting for its first content renders it before this frame. uikit already
  // shows one whose content is mounted, so javascript hears of it once this frame commits: a
  // timer wakes the run loop again, where the main queue would drain before the commit.
  if (!screen.view.subviews.count) return [self emitSelection:@"user" repeated:NO effect:NO];
  NSDictionary* selection = [self selection:@"user" repeated:NO effect:NO];
  __weak PeachTabs* weakSelf = self;
  [NSRunLoop.mainRunLoop addTimer:[NSTimer timerWithTimeInterval:0 repeats:NO block:^(NSTimer*) {
    PeachTabs* tabs = weakSelf;
    if (tabs && tabs->_emit) tabs->_emit(@"tabSelected", selection);
  }] forMode:NSRunLoopCommonModes];
}

- (void)tabBarController:(UITabBarController*)tabs didSelectViewController:(UIViewController*)controller {
  if (!_usesNativeTabItems) [self didSelectController:controller];
}

- (void)didSelectController:(UIViewController*)controller {
  if (![controller isKindOfClass:PeachTabScreenController.class]) {
    _controller.applying = NO;
    return;
  }
  PeachTabScreenController* screen = static_cast<PeachTabScreenController*>(controller);
  if (!screen.screenKey.length) {
    _controller.applying = NO;
    return;
  }
  if ([screen.screenKey isEqualToString:_selectedKey]) {
    _controller.applying = NO;
    [self progress:screen.screenKey origin:@"user"];
    [self emitSelection:@"user" repeated:YES effect:NO];
    return;
  }
  if (_transitionDelegate) {
    id<UIViewControllerTransitionCoordinator> transition = _controller.transitionCoordinator ?: controller.transitionCoordinator;
    __weak PeachTabs* weakSelf = self;
    if ([transition animateAlongsideTransition:nil
      completion:^(id<UIViewControllerTransitionCoordinatorContext> context) {
        [weakSelf finishUserSelection:screen cancelled:context.isCancelled];
      }]) return;
  }
  [self finishUserSelection:screen cancelled:NO];
}

- (id<UIViewControllerAnimatedTransitioning>)tabBarController:(UITabBarController*)tabs
    animationControllerForTransitionFromViewController:(UIViewController*)from
                                      toViewController:(UIViewController*)to {
  if (_hasState && [_transitionDelegate respondsToSelector:_cmd])
    return [_transitionDelegate tabBarController:tabs animationControllerForTransitionFromViewController:from toViewController:to];
  return nil;
}

- (id<UIViewControllerInteractiveTransitioning>)tabBarController:(UITabBarController*)tabs
    interactionControllerForAnimationController:(id<UIViewControllerAnimatedTransitioning>)animation {
  if ([_transitionDelegate respondsToSelector:_cmd])
    return [_transitionDelegate tabBarController:tabs interactionControllerForAnimationController:animation];
  return nil;
}

- (BOOL)tabBarController:(UITabBarController*)tabs shouldSelectTab:(UITab*)tab {
  return [self shouldSelectController:tab.viewController];
}

- (void)tabBarController:(UITabBarController*)tabs didSelectTab:(UITab*)tab previousTab:(UITab*)previous {
  if (!_updatingTabItems) [self didSelectController:tab.viewController];
}

- (void)detach {
  _emit = nil;
  _controller.delegate = nil;
  _controller.selectionChanged = nil;
  for (PeachTabScreenController* screen in _screens.allValues) screen.owner = nil;
  PeachDetachController(_controller);
  [_barSlot removeFromSuperview];
  _barSlot = nil;
  _accessory = nil;
}

- (void)dealloc { [self detach]; }
@end
