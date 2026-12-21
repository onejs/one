#import "PeachToolbar.h"
#if !defined(__wasm__)
#import "PeachImage.h"
#endif
#import "PeachGestures.h"
#import "PeachMenu.h"
#import <objc/runtime.h>
#include <algorithm>
#include <utility>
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

static UIFont* toolbarFont(const peach_container::BarFont& font, CGFloat defaultSize) {
  const CGFloat size = font.size.value_or(0) ?: defaultSize;
  const double weightValue = font.weight.value_or(0);
  const UIFontWeight weight = weightValue > 0 ? PeachFontWeight(static_cast<uint32_t>(std::min(weightValue, 900.0)))
    : UIFontWeightRegular;
  NSString* family = PeachRecordString(font.family);
  if (!family.length || [family isEqualToString:@"System"]) return [UIFont systemFontOfSize:size weight:weight];
  if (UIFont* named = [UIFont fontWithName:family size:size]) return named;
  UIFontDescriptor* descriptor = [UIFontDescriptor fontDescriptorWithFontAttributes:@{
    UIFontDescriptorFamilyAttribute: family,
    UIFontDescriptorTraitsAttribute: @{UIFontWeightTrait: @(weight)},
  }];
  return [UIFont fontWithDescriptor:descriptor size:size];
}

@interface PeachToolbarEntry () <PeachToolbarParent>
@property(nonatomic, weak) id<PeachToolbarParent> parent;
- (UIMenuElement*)element;
- (UIBarButtonItem*)barButtonItem:(UIViewController*)controller changed:(BOOL*)changed;
@end

@implementation PeachToolbarEntry {
  NSString* _kind;
  ToolbarEntry _spec;
  PeachContainerEmit _emit;
  NSMutableArray<NSNumber*>* _nodes;
  NSArray<PeachToolbarEntry*>* _children;
  UIView* _customView;
  PeachProjectedInputView* _customHost;
  __weak UIViewController* _owner;
  __weak UIBarButtonItem* _button;
}
- (instancetype)initWithKind:(NSString*)kind {
  if ((self = [super init])) { _kind = kind; _nodes = [NSMutableArray array]; _children = @[]; }
  return self;
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readToolbarEntry({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid toolbar entry record"];
  // selection changes the state of a button already on the bar.
  auto previous = std::exchange(_spec, std::move(*spec));
  previous.selected = _spec.selected;
  if (previous != _spec) _button = nil;
  _emit = emit;
  [self.parent entryChanged];
}
- (void)child:(peach_node)node { [_nodes addObject:@(node)]; }
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if ([_kind isEqual:@"toolbarItem"]) {
    UIView* customView = _nodes.count ? [views viewForNode:_nodes.firstObject.unsignedLongLongValue] : nil;
    if (customView != _customView) {
      _button = nil;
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
  _button = nil;
  _emit = nil;
}
- (void)entryChanged { _button = nil; [self.parent entryChanged]; }
- (void)selected { if (_emit) _emit(@"selected", @{}); }
- (UIImage*)image:(const std::optional<peach_container::BarImage>&)image {
  if (!image) return nil;
  __weak PeachToolbarEntry* weakSelf = self;
  return PeachRecordBarImage(*image, self, ^(UIImage*) { [weakSelf entryChanged]; });
}
- (UIMenuElement*)element {
  NSMutableArray<UIMenuElement*>* children = nil;
  if (_children.count) {
    children = [NSMutableArray arrayWithCapacity:_children.count];
    for (PeachToolbarEntry* child in _children) [children addObject:[child element]];
  }
  PeachMenuRecord* record = [[PeachMenuRecord alloc] initWithTitle:PeachRecordString(_spec.title) ?: @""
    image:[self image:_spec.icon] identifier:nil subtitle:PeachRecordString(_spec.subtitle)
    discoverabilityTitle:children ? nil : PeachRecordString(_spec.discoverabilityLabel)];
  if (children) {
    const UIMenuOptions options = PeachMenuOptions(_spec.singleSelection, _spec.displayAsPalette,
      _spec.displayInline, _spec.destructive);
    return [record makeMenuWithOptions:options children:children
      preferredSize:PeachMenuPreferredSize(_spec.preferredElementSize)];
  }
  const UIMenuElementAttributes attributes = PeachMenuAttributes(_spec.disabled, _spec.destructive,
    _spec.hidden, _spec.keepPresented);
  const UIMenuElementState state = _spec.isOn ? UIMenuElementStateOn : UIMenuElementStateOff;
  __weak PeachToolbarEntry* weakSelf = self;
  return [record makeActionWithAttributes:attributes state:state handler:^{ [weakSelf selected]; }];
}
- (UIBarButtonItem*)barButtonItem:(UIViewController*)controller changed:(BOOL*)changed {
  if (_spec.hidden) return nil;
  if (UIBarButtonItem* current = _button; current && _owner == controller) {
    if (current.selected != _spec.selected) {
      current.selected = _spec.selected;
      *changed = YES;
    }
    return current;
  }
  *changed = YES;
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
  // uikit aliases done and prominent to the same style
  const auto barStyle = _spec.barButtonItemStyle;
  item.style = barStyle == ToolbarEntry::Style::done || barStyle == ToolbarEntry::Style::prominent
    ? UIBarButtonItemStyleDone : UIBarButtonItemStylePlain;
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
  if (!_customView && type != Type::searchBar && [_kind isEqual:@"toolbarItem"]) {
    _owner = controller;
    _button = item;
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
  BOOL changed = NO;
  for (PeachToolbarEntry* entry in _entries)
    if (UIBarButtonItem* item = [entry barButtonItem:controller changed:&changed]) [items addObject:item];
  if (changed || ![items isEqualToArray:controller.toolbarItems])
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
