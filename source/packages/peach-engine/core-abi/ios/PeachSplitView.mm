#import "PeachSplitView.h"

#include "../../native/core/containers/split_view_record.h"

using peach_container::SplitView;

static NSArray<NSString*>* displayModes() {
  return @[@"automatic", @"secondaryOnly", @"oneBesideSecondary", @"oneOverSecondary",
    @"twoBesideSecondary", @"twoOverSecondary", @"twoDisplaceSecondary"];
}

// a record column (none, primary, supplementary, secondary)
static std::optional<UISplitViewControllerColumn> splitColumn(uint8_t column) {
  switch (column) {
    case 1: return UISplitViewControllerColumnPrimary;
    case 2: return UISplitViewControllerColumnSupplementary;
    case 3: return UISplitViewControllerColumnSecondary;
    default: return std::nullopt;
  }
}

@interface PeachSplitScreen : UIViewController <PeachScrollScreen, PeachSplitColumn>
@property(nonatomic, copy) void (^emit)(NSString*, NSDictionary*);
@property(nonatomic, copy) void (^place)(CGRect);
@property(nonatomic, weak) UIView* splitView;
@property(nonatomic, strong) UIView* columnView;
- (void)publishFrame;
@end

@implementation PeachSplitScreen {
  CGRect _frame;
  UIBarButtonItemGroup* _hideGroup;
}
- (void)viewWillAppear:(BOOL)animated { [super viewWillAppear:animated]; self.emit(@"onWillAppear", @{}); }
- (void)viewDidAppear:(BOOL)animated { [super viewDidAppear:animated]; self.emit(@"onDidAppear", @{}); [self publishFrame]; }
- (void)viewWillDisappear:(BOOL)animated { [super viewWillDisappear:animated]; self.emit(@"onWillDisappear", @{}); }
- (void)viewDidDisappear:(BOOL)animated { [super viewDidDisappear:animated]; self.emit(@"onDidDisappear", @{}); }
- (void)viewDidLayoutSubviews {
  [super viewDidLayoutSubviews];
  if (self.columnView != self.view) {
    // a tiled secondary can extend under the sidebar, with the divider represented by its safe area.
    // the far edge is the window's, where a stack draws its own bar and safe area.
    const UIEdgeInsets safe = self.view.safeAreaInsets;
    const BOOL sidebarLeft = (self.splitViewController.primaryEdge == UISplitViewControllerPrimaryEdgeLeading) ==
        (self.view.effectiveUserInterfaceLayoutDirection == UIUserInterfaceLayoutDirectionLeftToRight);
    const CGRect frame = UIEdgeInsetsInsetRect(self.view.bounds,
        UIEdgeInsetsMake(0, sidebarLeft ? safe.left : 0, 0, sidebarLeft ? 0 : safe.right));
    if (!CGRectEqualToRect(self.columnView.frame, frame)) self.columnView.frame = frame;
  }
  [self pinHideButton];
  [self publishFrame];
}
// uikit draws the sidebar's hide button on the column's own bar, which a nested stack's bar replaces
- (void)pinHideButton {
  UINavigationController* stack = nil;
  for (UIViewController* child in self.childViewControllers)
    if ([child isKindOfClass:UINavigationController.class]) stack = (UINavigationController*)child;
  UINavigationItem* item = stack.viewControllers.firstObject.navigationItem;
  UISplitViewController* split = self.splitViewController;
  if (!item || [split viewControllerForColumn:UISplitViewControllerColumnPrimary] != self.navigationController) return;
  const BOOL shows = !split.collapsed && split.displayModeButtonVisibility != UISplitViewControllerDisplayModeButtonVisibilityNever;
  if (shows && !_hideGroup) {
    __weak UISplitViewController* weakSplit = split;
    UIAction* hide = [UIAction actionWithTitle:@"Hide Sidebar" image:[UIImage systemImageNamed:@"sidebar.leading"]
      identifier:nil handler:^(UIAction*) { [weakSplit hideColumn:UISplitViewControllerColumnPrimary]; }];
    _hideGroup = [UIBarButtonItemGroup fixedGroupWithRepresentativeItem:nil
      items:@[[[UIBarButtonItem alloc] initWithPrimaryAction:hide]]];
  }
  UIBarButtonItemGroup* group = shows ? _hideGroup : nil;
  if (item.pinnedTrailingGroup != group) item.pinnedTrailingGroup = group;
}
- (void)addChildViewController:(UIViewController*)child {
  [super addChildViewController:child];
  if ([child isKindOfClass:UINavigationController.class])
    [self.navigationController setNavigationBarHidden:YES animated:NO];
}
- (UIBarButtonItem*)sidebarToggle {
  UISplitViewController* split = self.splitViewController;
  return split.showsSecondaryOnlyButton &&
      [split viewControllerForColumn:UISplitViewControllerColumnSecondary] == self.navigationController
    ? split.displayModeButtonItem : nil;
}
- (void)publishFrame {
  if (!self.viewIfLoaded.window || !self.splitView) return;
  const CGRect frame = [self.columnView convertRect:self.columnView.bounds toView:self.splitView];
  if (CGRectEqualToRect(frame, _frame)) return;
  _frame = frame;
  self.place(frame);
}
@end

@interface PeachSplitController : UISplitViewController
@property(nonatomic) UIInterfaceOrientationMask orientation;
@end
@implementation PeachSplitController
- (UIInterfaceOrientationMask)supportedInterfaceOrientations {
  return self.orientation ?: [super supportedInterfaceOrientations];
}
@end

static CGFloat metric(const std::optional<double>& value) {
  return value && *value >= 0 ? *value : UISplitViewControllerAutomaticDimension;
}

static void widths(UISplitViewController* split, const SplitView& next, const SplitView* previous) {
  using namespace peach_container;
#define APPLY_WIDTH(property, index) \
  if (next.metrics[index] || (previous && previous->metrics[index])) split.property = metric(next.metrics[index])
#define APPLY_PREFERRED(column, index) \
  if (next.metrics[index] || (previous && previous->metrics[index])) { \
    const CGFloat to = metric(next.metrics[index]); \
    const CGFloat old = previous ? metric(previous->metrics[index]) : automatic; \
    if (old >= 1 && to < 1) split.preferred##column##ColumnWidth = automatic; \
    if (old >= 0 && old < 1 && (to < 0 || to >= 1)) \
      split.preferred##column##ColumnWidthFraction = automatic; \
    if (to >= 1) split.preferred##column##ColumnWidth = to; \
    else if (to >= 0) split.preferred##column##ColumnWidthFraction = to; \
  }

  const CGFloat automatic = UISplitViewControllerAutomaticDimension;
  APPLY_WIDTH(minimumPrimaryColumnWidth, kMinimumPrimary);
  APPLY_WIDTH(maximumPrimaryColumnWidth, kMaximumPrimary);
  APPLY_WIDTH(minimumSupplementaryColumnWidth, kMinimumSupplementary);
  APPLY_WIDTH(maximumSupplementaryColumnWidth, kMaximumSupplementary);
  APPLY_PREFERRED(Primary, kPreferredPrimary);
  APPLY_PREFERRED(Supplementary, kPreferredSupplementary);
  if (@available(iOS 26.0, *)) {
    APPLY_WIDTH(minimumSecondaryColumnWidth, kMinimumSecondary);
    APPLY_WIDTH(minimumInspectorColumnWidth, kMinimumInspector);
    APPLY_WIDTH(maximumInspectorColumnWidth, kMaximumInspector);
    APPLY_PREFERRED(Secondary, kPreferredSecondary);
    APPLY_PREFERRED(Inspector, kPreferredInspector);
  }
#undef APPLY_WIDTH
#undef APPLY_PREFERRED
}

@interface PeachSplitView () <UISplitViewControllerDelegate>
@end

@implementation PeachSplitView {
  PeachSplitController* _controller;
  NSArray<UIViewController*>* _columns;
  NSMutableArray<NSNumber*>* _children;
  NSDictionary<NSNumber*, UINavigationController*>* _screens;
  std::optional<SplitView> _spec;
  std::optional<SplitView> _applied;
  PeachContainerEmit _emit;
  double _lastRequest;
}
@synthesize placeContent = _placeContent;

- (instancetype)init {
  if ((self = [super init])) _children = [NSMutableArray array];
  return self;
}

- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readSplitView({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid split view record"];
  _spec = std::move(spec);
  _emit = [emit copy];
}

- (void)child:(peach_node)node { [_children addObject:@(node)]; }

- (BOOL)ownsView:(UIView*)view {
  for (UINavigationController* navigation in _screens.allValues)
    if (((PeachSplitScreen*)navigation.viewControllers.firstObject).columnView == view) return YES;
  return NO;
}

- (void)applyAppearance {
  const SplitView& spec = *_spec;
  // like the widths, an automatic visibility leaves the controller default untouched
  if (spec.displayModeButtonVisibility || (_applied && _applied->displayModeButtonVisibility))
    _controller.displayModeButtonVisibility =
      static_cast<UISplitViewControllerDisplayModeButtonVisibility>(spec.displayModeButtonVisibility);
  _controller.preferredSplitBehavior = static_cast<UISplitViewControllerSplitBehavior>(spec.preferredSplitBehavior);
  _controller.overrideUserInterfaceStyle = static_cast<UIUserInterfaceStyle>(spec.colorScheme);
  _controller.primaryEdge = static_cast<UISplitViewControllerPrimaryEdge>(spec.primaryEdge);
  _controller.presentsWithGesture = spec.presentsWithGesture;
  _controller.showsSecondaryOnlyButton = spec.showSecondaryToggleButton;
  if (@available(iOS 26.0, *))
    _controller.primaryBackgroundStyle = spec.primaryBackgroundNone
      ? UISplitViewControllerBackgroundStyleNone : UISplitViewControllerBackgroundStyleSidebar;
  if (!_applied || !spec.sameMetrics(*_applied))
    widths(_controller, spec, _applied ? &*_applied : nullptr);
  if (!_applied || spec.preferredDisplayMode != _applied->preferredDisplayMode)
    _controller.preferredDisplayMode = static_cast<UISplitViewControllerDisplayMode>(spec.preferredDisplayMode);
  const uint8_t orientation = spec.orientation < 9 ? spec.orientation : 0;
  const UIInterfaceOrientationMask masks[] = {0, UIInterfaceOrientationMaskAll,
    UIInterfaceOrientationMaskAllButUpsideDown, UIInterfaceOrientationMaskPortrait | UIInterfaceOrientationMaskPortraitUpsideDown,
    UIInterfaceOrientationMaskPortrait, UIInterfaceOrientationMaskPortraitUpsideDown,
    UIInterfaceOrientationMaskLandscape, UIInterfaceOrientationMaskLandscapeLeft, UIInterfaceOrientationMaskLandscapeRight};
  if (_controller.orientation != masks[orientation]) {
    _controller.orientation = masks[orientation];
    [_controller setNeedsUpdateOfSupportedInterfaceOrientations];
  }
}

- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (!_spec) {
    [_children removeAllObjects];
    return;
  }
  for (NSNumber* node in _children) {
    if (!_spec->column(node.doubleValue)) {
      // wait until every mounted child has column metadata (e.g. a column swapped while paused under Activity).
      [_children removeAllObjects];
      return;
    }
  }
  NSMutableDictionary* screens = [NSMutableDictionary dictionary];
  NSMutableArray<UINavigationController*>* ordered = [NSMutableArray arrayWithCapacity:3];
  UINavigationController* inspector = nil;
  for (NSNumber* node in _children) {
    const auto& column = *_spec->column(node.doubleValue);
    UINavigationController* navigation = _screens[node];
    if (!navigation) {
      PeachSplitScreen* screen = [PeachSplitScreen new];
      UIView* columnView = PeachTakeControllerView(views, node.unsignedLongLongValue);
      screen.columnView = columnView;
      if (column.insetToHorizontalSafeArea) {
        screen.view = [UIView new];
        [screen.view addSubview:columnView];
      } else screen.view = columnView;
      screen.splitView = container;
      const NSString* key = node.stringValue;
      __weak PeachSplitView* weakSelf = self;
      screen.emit = ^(NSString* event, NSDictionary* payload) {
        PeachSplitView* owner = weakSelf;
        if (!owner || !owner->_emit) return;
        NSMutableDictionary* result = [payload mutableCopy];
        result[@"column"] = key;
        owner->_emit(event, result);
      };
      const peach_node column = node.unsignedLongLongValue;
      screen.place = ^(CGRect frame) {
        PeachSplitView* owner = weakSelf;
        if (owner.placeContent) owner.placeContent(column, frame);
      };
      navigation = [[UINavigationController alloc] initWithRootViewController:screen];
    }
    screens[node] = navigation;
    if (column.inspector) {
      NSAssert(!inspector, @"a split view takes one inspector");
      inspector = navigation;
    } else [ordered addObject:navigation];
  }
  [_children removeAllObjects];
  NSAssert(ordered.count == 2 || ordered.count == 3, @"a split view takes two or three columns");
  if (!_controller) {
    _controller = [[PeachSplitController alloc] initWithStyle:ordered.count == 2
      ? UISplitViewControllerStyleDoubleColumn : UISplitViewControllerStyleTripleColumn];
    _controller.delegate = self;
  }
  _screens = screens;
  const BOOL first = !_controller.parentViewController;
  if (first) [self applyAppearance];
  // a collapsed split reports one column, and setting its columns again drops the one it shows
  if (![_columns isEqualToArray:ordered]) {
    _columns = ordered;
    _controller.viewControllers = ordered;
  }
  if (@available(iOS 26.0, *)) {
    UIViewController* previous = [_controller viewControllerForColumn:UISplitViewControllerColumnInspector];
    if (previous != inspector)
      [_controller setViewController:inspector forColumn:UISplitViewControllerColumnInspector];
  }
  if (first) {
    UIViewController* parent = PeachContainingController(container);
    NSAssert(parent, @"a split view requires a containing view controller");
    PeachAttachController(parent, _controller, container, true);
  } else {
    if (!CGRectEqualToRect(_controller.view.frame, container.bounds))
      _controller.view.frame = container.bounds;
    if (_spec != _applied) [self applyAppearance];
  }
  if (@available(iOS 26.0, *)) {
    if (inspector && (!_applied || _spec->showInspector != _applied->showInspector)) {
      if (_spec->showInspector) [_controller showColumn:UISplitViewControllerColumnInspector];
      else [_controller hideColumn:UISplitViewControllerColumnInspector];
    }
  }
  if (_spec->requestId > _lastRequest) {
    _lastRequest = _spec->requestId;
    if (auto column = splitColumn(_spec->requestColumn)) [_controller showColumn:*column];
  }
  _applied = _spec;
}

- (void)splitViewControllerDidCollapse:(UISplitViewController*)controller { if (_emit) _emit(@"onCollapse", @{}); }
- (void)splitViewControllerDidExpand:(UISplitViewController*)controller { if (_emit) _emit(@"onExpand", @{}); }

- (UISplitViewControllerColumn)splitViewController:(UISplitViewController*)controller
       topColumnForCollapsingToProposedTopColumn:(UISplitViewControllerColumn)proposed {
  const auto column = _spec ? splitColumn(_spec->topColumnForCollapsing) : std::nullopt;
  return column.value_or(proposed);
}

- (void)splitViewController:(UISplitViewController*)controller didHideColumn:(UISplitViewControllerColumn)column {
  if (@available(iOS 26.0, *)) {
    if (_emit && column == UISplitViewControllerColumnInspector &&
        ![controller viewControllerForColumn:column].viewIfLoaded.window) _emit(@"onInspectorHide", @{});
  }
}

- (void)splitViewController:(UISplitViewController*)controller willChangeToDisplayMode:(UISplitViewControllerDisplayMode)mode {
  if (_emit && controller.displayMode != mode) {
    NSArray* names = displayModes();
    _emit(@"onDisplayModeWillChange",
      @{@"currentDisplayMode": names[controller.displayMode], @"nextDisplayMode": names[mode]});
  }
  __weak PeachSplitView* weakSelf = self;
  [controller.transitionCoordinator animateAlongsideTransition:nil completion:^(id<UIViewControllerTransitionCoordinatorContext> context) {
    PeachSplitView* owner = weakSelf;
    if (!owner) return;
    for (UINavigationController* navigation in owner->_screens.allValues)
      [(PeachSplitScreen*)navigation.viewControllers.firstObject publishFrame];
  }];
}

- (void)detach {
  _emit = nil;
  _controller.delegate = nil;
  PeachDetachController(_controller);
  _controller = nil;
  _columns = nil;
  _screens = nil;
}
- (void)dealloc { [self detach]; }
@end
