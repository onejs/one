#import "PeachToolbar.h"
#if !defined(__wasm__)
#import "PeachImage.h"
#endif
#import "PeachGestures.h"
#import <objc/runtime.h>
#include <algorithm>
#include "One-Swift.h"
#include "../../native/core/containers/toolbar_record.h"

using peach_container::ToolbarEntry;

static char toolbarAttachment;

#if defined(__wasm__)
UIImage* PeachRecordBarImage(const peach_container::BarImage& image, id waiter, void (^loaded)(UIImage*));
#endif

@interface PeachToolbarAttachment : NSObject
@property(nonatomic, weak) PeachToolbar* owner;
@property(nonatomic) BOOL visible;
@end

@implementation PeachToolbarAttachment
@end

BOOL PeachToolbarVisible(UIViewController* controller) {
  PeachToolbarAttachment* attachment = objc_getAssociatedObject(controller, &toolbarAttachment);
  return attachment.owner && attachment.visible;
}

@protocol PeachToolbarParent <NSObject>
- (void)entryChanged;
@end

static NSArray<PeachToolbarEntry*>* toolbarEntries(NSArray<NSNumber*>* nodes, id<PeachViewLookup> views) {
  NSMutableArray* entries = [NSMutableArray array];
  for (NSNumber* node in nodes) {
    id entry = [views containerForNode:node.unsignedLongLongValue];
    if ([entry isKindOfClass:PeachToolbarEntry.class]) [entries addObject:entry];
  }
  return entries;
}

static UIBarButtonItemStyle toolbarStyle(ToolbarEntry::Style style) {
  if (style == ToolbarEntry::Style::done) return UIBarButtonItemStyleDone;
  if (style == ToolbarEntry::Style::prominent) {
    if (@available(iOS 26.0, *)) return UIBarButtonItemStyleProminent;
    return UIBarButtonItemStyleDone;
  }
  return UIBarButtonItemStylePlain;
}

static UIFont* toolbarFont(const peach_container::BarFont& font, CGFloat defaultSize) {
  const CGFloat size = font.size.value_or(0) ?: defaultSize;
  constexpr double regular = 400;
  const double weightValue = font.weight.value_or(regular);
  const UIFontWeight weights[] = {UIFontWeightUltraLight, UIFontWeightThin, UIFontWeightLight,
    UIFontWeightRegular, UIFontWeightMedium, UIFontWeightSemibold, UIFontWeightBold, UIFontWeightHeavy,
    UIFontWeightBlack};
  const UIFontWeight weight = weights[(int(std::clamp(weightValue > 0 ? weightValue : regular, 100.0, 900.0)) + 50) / 100 - 1];
  NSString* family = PeachRecordString(font.family);
  if (!family.length || [family isEqualToString:@"System"]) return [UIFont systemFontOfSize:size weight:weight];
  UIFontDescriptor* descriptor = [UIFontDescriptor fontDescriptorWithFontAttributes:@{
    UIFontDescriptorFamilyAttribute: family,
    UIFontDescriptorTraitsAttribute: @{UIFontWeightTrait: @(weight)},
  }];
  return [UIFont fontWithName:family size:size] ?: [UIFont fontWithDescriptor:descriptor size:size];
}

@interface PeachToolbarEntry () <PeachToolbarParent>
@property(nonatomic, weak) id<PeachToolbarParent> parent;
- (UIMenuElement*)element;
- (UIBarButtonItem*)barButtonItem:(UIViewController*)controller;
@end

@implementation PeachToolbarEntry {
  NSString* _kind;
  ToolbarEntry _spec;
  PeachContainerEmit _emit;
  NSMutableArray<NSNumber*>* _nodes;
  NSArray<PeachToolbarEntry*>* _children;
  UIView* _customView;
  PeachProjectedInputView* _customHost;
}
- (instancetype)initWithKind:(NSString*)kind {
  if ((self = [super init])) { _kind = kind; _nodes = [NSMutableArray array]; _children = @[]; }
  return self;
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readToolbarEntry({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid toolbar entry record"];
  _spec = std::move(*spec);
  _emit = emit;
  [self.parent entryChanged];
}
- (void)child:(peach_node)node { [_nodes addObject:@(node)]; }
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if ([_kind isEqual:@"toolbarItem"]) {
    UIView* customView = _nodes.count ? [views viewForNode:_nodes.firstObject.unsignedLongLongValue] : nil;
    if (customView != _customView) {
      [_customView removeFromSuperview];
      _customView = customView;
    }
    if (_customView) {
      if (!_customHost) _customHost = [PeachProjectedInputView new];
      _customHost.inputOriginNode = _nodes.firstObject.unsignedLongLongValue;
      _customHost.bounds = {CGPointZero, [views layoutSizeForNode:_customHost.inputOriginNode]};
      if (_customView.superview != _customHost) [_customHost addSubview:_customView];
      _customView.frame = _customHost.bounds;
    }
  } else {
    _children = toolbarEntries(_nodes, views);
    for (PeachToolbarEntry* child in _children) child.parent = self;
  }
  [_nodes removeAllObjects];
  [self.parent entryChanged];
}
- (BOOL)ownsView:(UIView*)view { return view == _customView; }
- (PeachInputView*)inputView { return _customView ? _customHost : nil; }
- (void)detach {
  [_customView removeFromSuperview];
  _customView = nil;
  _customHost = nil;
  _emit = nil;
}
- (void)entryChanged { [self.parent entryChanged]; }
- (void)selected { if (_emit) _emit(@"selected", @{}); }
- (UIImage*)image:(const std::optional<peach_container::BarImage>&)image {
  if (!image) return nil;
  __weak PeachToolbarEntry* weakSelf = self;
  return PeachRecordBarImage(*image, self, ^(UIImage*) { [weakSelf entryChanged]; });
}
- (UIMenuElement*)element {
  if (_children.count) {
    NSMutableArray* elements = [NSMutableArray array];
    for (PeachToolbarEntry* child in _children) [elements addObject:[child element]];
    UIMenuOptions options = 0;
    if (_spec.displayAsPalette) options |= UIMenuOptionsDisplayAsPalette;
    if (_spec.singleSelection) options |= UIMenuOptionsSingleSelection;
    if (_spec.displayInline) options |= UIMenuOptionsDisplayInline;
    if (_spec.destructive) options |= UIMenuOptionsDestructive;
    const UIMenuElementSize sizes[] = {UIMenuElementSizeAutomatic, UIMenuElementSizeSmall, UIMenuElementSizeMedium,
      UIMenuElementSizeLarge};
    const UIMenuElementSize preferredSize = sizes[_spec.preferredElementSize < 4 ? _spec.preferredElementSize : 0];
    PeachMenuRecord* record = [[PeachMenuRecord alloc] initWithTitle:PeachRecordString(_spec.title) ?: @""
      image:[self image:_spec.icon] identifier:nil subtitle:PeachRecordString(_spec.subtitle) discoverabilityTitle:nil];
    return [record makeMenuWithOptions:options children:elements preferredSize:preferredSize];
  }
  UIMenuElementAttributes flags = 0;
  if (_spec.destructive) flags |= UIMenuElementAttributesDestructive;
  if (_spec.disabled) flags |= UIMenuElementAttributesDisabled;
  if (_spec.hidden) flags |= UIMenuElementAttributesHidden;
  if (_spec.keepPresented) flags |= UIMenuElementAttributesKeepsMenuPresented;
  UIMenuElementState state = _spec.isOn ? UIMenuElementStateOn : UIMenuElementStateOff;
  PeachMenuRecord* record = [[PeachMenuRecord alloc] initWithTitle:PeachRecordString(_spec.title) ?: @""
    image:[self image:_spec.icon] identifier:nil subtitle:PeachRecordString(_spec.subtitle)
    discoverabilityTitle:PeachRecordString(_spec.discoverabilityLabel)];
  __weak PeachToolbarEntry* weakSelf = self;
  return [record makeActionWithAttributes:flags state:state handler:^{ [weakSelf selected]; }];
}
- (UIBarButtonItem*)barButtonItem:(UIViewController*)controller {
  if (_spec.hidden) return nil;
  using Type = ToolbarEntry::Type;
  const Type type = _spec.type;
  UIBarButtonItem* item;
  BOOL content = NO;
  if ([_kind isEqual:@"menuAction"]) {
    item = [[UIBarButtonItem alloc] initWithTitle:PeachRecordString(_spec.label) image:[self image:_spec.icon]
      target:nil action:nil menu:(UIMenu*)[self element]];
    item.preferredMenuElementOrder = UIContextMenuConfigurationElementOrderFixed;
  } else if (_customView) {
    item = [[UIBarButtonItem alloc] initWithCustomView:_customHost];
    item.target = self;
    item.action = @selector(selected);
    content = type == Type::normal;
  } else if (type == Type::fluidSpacer) {
    item = [UIBarButtonItem flexibleSpaceItem];
  } else if (type == Type::fixedSpacer) {
    item = [UIBarButtonItem fixedSpaceItemOfWidth:_spec.width.value_or(0)];
  } else if (type == Type::searchBar) {
    if (@available(iOS 26.0, *)) {
      if (controller.navigationController.navigationBarHidden) return nil;
      item = controller.navigationItem.searchBarPlacementBarButtonItem;
    } else return nil;
  } else {
    item = [UIBarButtonItem new];
    item.title = PeachRecordString(_spec.title) ?: @"";
    item.image = [self image:_spec.systemImage];
    item.target = self;
    item.action = @selector(selected);
    content = YES;
  }
  if (content || [_kind isEqual:@"menuAction"]) item.tintColor = PeachRecordColor(_spec.tintColor);
  if (@available(iOS 26.0, *)) {
    item.identifier = PeachRecordString(_spec.identifier);
    item.hidesSharedBackground = _spec.hidesSharedBackground;
    if (_spec.sharesBackground) item.sharesBackground = *_spec.sharesBackground;
    if (const auto& badge = _spec.badge) {
      UIBarButtonItemBadge* value = badge->value ? [UIBarButtonItemBadge badgeWithString:PeachRecordString(badge->value)]
        : [UIBarButtonItemBadge indicatorBadge];
      if (badge->background) value.backgroundColor = PeachRecordColor(badge->background);
      if (badge->foreground) value.foregroundColor = PeachRecordColor(badge->foreground);
      if (badge->font.any()) value.font = toolbarFont(badge->font, UIFont.smallSystemFontSize);
      item.badge = value;
    }
  }
  item.style = toolbarStyle(_spec.barButtonItemStyle);
  if (_spec.width && type != Type::fixedSpacer) item.width = *_spec.width;
  item.selected = _spec.selected;
  item.enabled = !_spec.disabled;
  item.accessibilityLabel = PeachRecordString(_spec.accessibilityLabel)
    ?: ([_kind isEqual:@"menuAction"] ? PeachRecordString(_spec.label) : nil);
  item.accessibilityHint = PeachRecordString(_spec.accessibilityHint);
  if (const auto& style = _spec.titleStyle) {
    NSMutableDictionary* attributes = [NSMutableDictionary dictionary];
    if (UIColor* color = PeachRecordColor(style->color)) attributes[NSForegroundColorAttributeName] = color;
    if (style->font.any()) attributes[NSFontAttributeName] = toolbarFont(style->font, UIFont.buttonFontSize);
    [item setTitleTextAttributes:attributes forState:UIControlStateNormal];
  }
  return item;
}
@end

@interface PeachToolbar () <PeachToolbarParent>
@end

@interface PeachToolbarWindowObserver : UIView
@property(nonatomic, weak) PeachToolbar* toolbar;
@end

@implementation PeachToolbarWindowObserver
- (void)didMoveToWindow {
  [super didMoveToWindow];
  if (self.window) [self.toolbar entryChanged];
}
@end

@implementation PeachToolbar {
  ToolbarEntry _spec;
  NSMutableArray<NSNumber*>* _nodes;
  NSArray<PeachToolbarEntry*>* _entries;
  PeachToolbarWindowObserver* _windowObserver;
  __weak UIViewController* _controller;
  BOOL _pending;
}
- (instancetype)init {
  if ((self = [super init])) { _nodes = [NSMutableArray array]; _entries = @[]; }
  return self;
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readToolbarEntry({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid toolbar record"];
  _spec = std::move(*spec);
  [self entryChanged];
}
- (void)child:(peach_node)node { [_nodes addObject:@(node)]; }
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (!_windowObserver) {
    _windowObserver = [PeachToolbarWindowObserver new];
    _windowObserver.hidden = YES;
    _windowObserver.toolbar = self;
  }
  if (_windowObserver.superview != container) [container addSubview:_windowObserver];
  _entries = toolbarEntries(_nodes, views);
  [_nodes removeAllObjects];
  for (PeachToolbarEntry* entry in _entries) entry.parent = self;
  [self entryChanged];
}
- (BOOL)ownsView:(UIView*)view { return NO; }
// the toolbar belongs to the screen controller the navigation controller holds
- (UIViewController*)screen {
  UIViewController* controller = PeachContainingController(_windowObserver.superview);
  while (controller.parentViewController && ![controller.parentViewController isKindOfClass:UINavigationController.class])
    controller = controller.parentViewController;
  return controller.navigationController ? controller : nil;
}
- (void)entryChanged {
  if (_pending) return;
  _pending = YES;
  dispatch_async(dispatch_get_main_queue(), ^{
    self->_pending = NO;
    [self apply];
  });
}
- (void)apply {
  UIViewController* controller = [self screen];
  if (_controller != controller) [self clearToolbarFrom:_controller];
  _controller = controller;
  if (!controller) return;
  const BOOL animated = _spec.animated.value_or(true);
  NSMutableArray* items = [NSMutableArray array];
  for (PeachToolbarEntry* entry in _entries)
    if (UIBarButtonItem* item = [entry barButtonItem:controller]) [items addObject:item];
  [controller setToolbarItems:items animated:animated];
  const BOOL visible = !_spec.hidden;
  PeachToolbarAttachment* attachment = objc_getAssociatedObject(controller, &toolbarAttachment);
  if (!attachment) {
    attachment = [PeachToolbarAttachment new];
    objc_setAssociatedObject(controller, &toolbarAttachment, attachment, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  attachment.owner = self;
  attachment.visible = visible;
  UINavigationController* navigation = controller.navigationController;
  if (navigation.topViewController == controller && navigation.toolbarHidden == visible)
    [navigation setToolbarHidden:!visible animated:animated];
}
- (void)clearToolbarFrom:(UIViewController*)controller {
  PeachToolbarAttachment* attachment = objc_getAssociatedObject(controller, &toolbarAttachment);
  if (attachment.owner != self) return;
  objc_setAssociatedObject(controller, &toolbarAttachment, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  [controller setToolbarItems:nil animated:YES];
  UINavigationController* navigation = controller.navigationController;
  if (navigation.topViewController == controller && !navigation.toolbarHidden)
    [navigation setToolbarHidden:YES animated:YES];
}
- (void)detach {
  [self unmount];
  _entries = @[];
}
- (void)unmount {
  [self clearToolbarFrom:_controller];
  _controller = nil;
  [_windowObserver removeFromSuperview];
  _windowObserver = nil;
}
@end
