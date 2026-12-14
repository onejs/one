#import "PeachMenu.h"
#import "PeachGestures.h"
#include "PeachSwiftUILink.h"
#import <TargetConditionals.h>
#if !defined(__wasm__)
#import "PeachDrawnRow.h"
#import "PeachImage.h"
#endif
#if TARGET_OS_SIMULATOR && !defined(__wasm__)
#import "PeachSimulatorTestSession.h"
#endif
#import <objc/runtime.h>
#include <memory>
#include "One-Swift.h"

@interface PeachMenu ()
- (void)event:(NSString*)event payload:(NSDictionary*)payload;
@end

@interface PeachContextMenuButton : UIButton
@property(nonatomic, weak) PeachContextMenu* owner;
@end
static NSArray<NSValue*>* PeachLayoutOf(UIView* root) {
  NSMutableArray<NSValue*>* frames = [NSMutableArray array];
  auto visit = [&](auto&& self, UIView* view) -> void {
    [frames addObject:[NSValue valueWithCGRect:view.frame]];
    for (UIView* child in view.subviews) self(self, child);
  };
  if (root) visit(visit, root);
  return frames;
}

@implementation PeachContextMenuButton
- (void)setHighlighted:(BOOL)highlighted {
  [super setHighlighted:highlighted];
  // uikit can deliver the new press with its highlighted property already set.
  PeachHighlightControl(self, highlighted);
}
- (BOOL)pointInside:(CGPoint)point withEvent:(UIEvent*)event {
  if ([super pointInside:point withEvent:event]) return YES;
  // the trigger's hit slop reaches past the button, which uikit hit-tests by its bounds
  for (UIView* child in self.subviews)
    if ([child hitTest:[child convertPoint:point fromView:self] withEvent:event]) return YES;
  return NO;
}
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
  return [super hitTest:point withEvent:event] ? self : nil;
}
- (void)contextMenuInteraction:(UIContextMenuInteraction*)interaction
    willDisplayMenuForConfiguration:(UIContextMenuConfiguration*)configuration animator:(id<UIContextMenuInteractionAnimating>)animator {
  [super contextMenuInteraction:interaction willDisplayMenuForConfiguration:configuration animator:animator];
  [self.owner contextMenuInteraction:interaction willDisplayMenuForConfiguration:configuration animator:animator];
}
- (void)contextMenuInteraction:(UIContextMenuInteraction*)interaction
    willEndForConfiguration:(UIContextMenuConfiguration*)configuration animator:(id<UIContextMenuInteractionAnimating>)animator {
  [super contextMenuInteraction:interaction willEndForConfiguration:configuration animator:animator];
  [self.owner contextMenuInteraction:interaction willEndForConfiguration:configuration animator:animator];
}
@end

static char kTableContextMenu;

static NSArray<UIMenuElement*>* recordMenuChildren(const std::vector<peach_container::MenuElement>& children,
                                                   NSArray<NSNumber*>* path, PeachMenuFire fire, PeachMenuImage image) {
  NSMutableArray<UIMenuElement*>* elements = [NSMutableArray arrayWithCapacity:children.size()];
  for (size_t index = 0; index < children.size(); ++index)
    [elements addObject:PeachRecordMenuElement(children[index], [path arrayByAddingObject:@(index)], fire, image, NO)];
  return elements;
}

static BOOL sameDeferredMenuShell(const peach_container::MenuElement& a,
                                  const peach_container::MenuElement& b) {
  return a.menu && b.menu && !a.children.empty() && !b.children.empty() &&
    a.title == b.title && a.subtitle == b.subtitle && a.identifier == b.identifier &&
    a.discoverabilityTitle == b.discoverabilityTitle && a.image == b.image &&
    a.options == b.options && a.preferredSize == b.preferredSize;
}

static UIMenuOptions menuOptionsFor(const peach_container::MenuElement& element) {
  using peach_container::MenuElement;
  UIMenuOptions options = 0;
  if (element.options & MenuElement::kSingleSelection) options |= UIMenuOptionsSingleSelection;
  if (element.options & MenuElement::kDisplayAsPalette) options |= UIMenuOptionsDisplayAsPalette;
  if (element.options & MenuElement::kDisplayInline) options |= UIMenuOptionsDisplayInline;
  if (element.options & MenuElement::kDestructiveMenu) options |= UIMenuOptionsDestructive;
  return options;
}

static UIMenuElementSize menuPreferredSizeFor(const peach_container::MenuElement& element) {
  static const UIMenuElementSize sizes[] = {
    UIMenuElementSizeAutomatic, UIMenuElementSizeSmall, UIMenuElementSizeMedium, UIMenuElementSizeLarge,
  };
  return sizes[element.preferredSize < 4 ? element.preferredSize : 0];
}

UIMenuElement* PeachRecordMenuElement(const peach_container::MenuElement& element, NSArray<NSNumber*>* path,
                                      PeachMenuFire fire, PeachMenuImage image, BOOL deferChildren) {
  using peach_container::MenuElement;
  PeachMenuRecord* record = [[PeachMenuRecord alloc] initWithTitle:PeachRecordString(element.title)
    image:element.image ? image(*element.image) : nil identifier:PeachRecordString(element.identifier)
    subtitle:PeachRecordString(element.subtitle) discoverabilityTitle:PeachRecordString(element.discoverabilityTitle)];
  if (!element.menu) {
    UIMenuElementAttributes attributes = 0;
    if (element.attributes & MenuElement::kDisabled) attributes |= UIMenuElementAttributesDisabled;
    if (element.attributes & MenuElement::kDestructive) attributes |= UIMenuElementAttributesDestructive;
    if (element.attributes & MenuElement::kHidden) attributes |= UIMenuElementAttributesHidden;
    if (element.attributes & MenuElement::kKeepsMenuPresented) attributes |= UIMenuElementAttributesKeepsMenuPresented;
    const UIMenuElementState state = element.state == 1 ? UIMenuElementStateOn
      : element.state == 2 ? UIMenuElementStateMixed : UIMenuElementStateOff;
    NSString* identifier = PeachRecordString(element.identifier);
    return [record makeActionWithAttributes:attributes state:state handler:^{ fire(path, identifier); }];
  }
  NSArray<UIMenuElement*>* children;
  if (deferChildren && !element.children.empty()) {
    auto deferred = std::make_shared<const std::vector<MenuElement>>(element.children);
    children = @[[PeachMenuRecord deferred:^{ return recordMenuChildren(*deferred, path, fire, image); }]];
  } else children = recordMenuChildren(element.children, path, fire, image);
  return [record makeMenuWithOptions:menuOptionsFor(element) children:children
    preferredSize:menuPreferredSizeFor(element)];
}

static NSMutableArray<PeachContextMenuButton*>* PeachContextMenuButtonPool() {
  static NSMutableArray<PeachContextMenuButton*>* pool = [NSMutableArray arrayWithCapacity:16];
  return pool;
}

static PeachContextMenuButton* PeachAcquireContextMenuButton() {
  NSMutableArray<PeachContextMenuButton*>* pool = PeachContextMenuButtonPool();
  PeachContextMenuButton* button = pool.lastObject;
  if (button) {
    [pool removeLastObject];
    return button;
  }
  button = [PeachContextMenuButton new];
  button.isAccessibilityElement = NO;
  button.showsMenuAsPrimaryAction = YES;
  return button;
}

static void PeachRecycleContextMenuButton(PeachContextMenuButton* button) {
  if (!button) return;
  button.owner = nil;
  button.menu = nil;
  button.enabled = YES;
  button.highlighted = NO;
  button.accessibilityLabel = nil;
  button.accessibilityHint = nil;
  button.accessibilityValue = nil;
  button.accessibilityIdentifier = nil;
  button.isAccessibilityElement = NO;
  for (UIView* child in [button.subviews copy]) [child removeFromSuperview];
  [button removeFromSuperview];
  button.frame = CGRectZero;
  NSMutableArray<PeachContextMenuButton*>* pool = PeachContextMenuButtonPool();
  if (pool.count < 16) [pool addObject:button];
}

static BOOL PeachEqualOptionalString(NSString* a, NSString* b) {
  return a == b || [a isEqualToString:b];
}

static uint32_t gSettlingContextMenuCount = 0;

@implementation PeachContextMenu {
  PeachContextMenuButton* _button;
  UIContextMenuInteraction* _interaction;
  UIContextMenuInteraction* _displayedMenu;
  __weak UIView* _trigger;
  __weak UITableView* _table;
  peach_node _child;
  std::optional<peach_container::MenuElement> _menu;
  BOOL _disabled;
  BOOL _selected;
  PeachContainerEmit _emit;
  BOOL _settling;
  NSArray<NSValue*>* _pressLayout;
  UIView* _tablePreviewBacking;
}
+ (PeachContextMenu*)menuForView:(UIView*)view inTable:(UITableView*)table {
  PeachContextMenu* menu = objc_getAssociatedObject(view, &kTableContextMenu);
  return menu && menu->_table == table ? menu : nil;
}
+ (PeachContextMenu*)menuForConfiguration:(UIContextMenuConfiguration*)configuration {
  return objc_getAssociatedObject(configuration, &kTableContextMenu);
}
- (UIMenuElement*)element:(BOOL)deferChildren {
  if (!_menu) return nil;
  __weak PeachContextMenu* weakSelf = self;
  return PeachRecordMenuElement(*_menu, @[], ^(NSArray<NSNumber*>*, NSString* identifier) {
    PeachContextMenu* owner = weakSelf;
    if (!owner) return;
    owner->_selected = YES;
    if (owner->_emit) owner->_emit(@"action", @{@"id": identifier ?: @""});
  }, ^UIImage*(const peach_container::BarImage& image) {
#if !defined(__wasm__)
    return PeachCachedSystemSymbol(PeachRecordString(image.name));
#else
    return [UIImage systemImageNamed:PeachRecordString(image.name)];
#endif
  }, deferChildren);
}
- (UIMenu*)menu { return static_cast<UIMenu*>([self element:NO]); }
- (UIMenu*)primaryMenu {
  if (!_menu) return nil;
  if (!_menu->menu || _menu->children.empty()) return static_cast<UIMenu*>([self element:YES]);
  const peach_container::MenuElement& root = *_menu;
  PeachMenuImage resolveImage = ^UIImage*(const peach_container::BarImage& image) {
#if !defined(__wasm__)
    return PeachCachedSystemSymbol(PeachRecordString(image.name));
#else
    return [UIImage systemImageNamed:PeachRecordString(image.name)];
#endif
  };
  PeachMenuRecord* record = [[PeachMenuRecord alloc] initWithTitle:PeachRecordString(root.title)
    image:root.image ? resolveImage(*root.image) : nil identifier:PeachRecordString(root.identifier)
    subtitle:PeachRecordString(root.subtitle) discoverabilityTitle:PeachRecordString(root.discoverabilityTitle)];
  __weak PeachContextMenu* weakSelf = self;
  PeachMenuFire fire = ^(NSArray<NSNumber*>*, NSString* identifier) {
    PeachContextMenu* owner = weakSelf;
    if (!owner) return;
    owner->_selected = YES;
    if (owner->_emit) owner->_emit(@"action", @{@"id": identifier ?: @""});
  };
  // read the latest _menu children when opened so child updates on a closed menu skip UIButton.setMenu:
  UIMenuElement* deferred = [PeachMenuRecord deferred:^NSArray<UIMenuElement*>* {
    PeachContextMenu* owner = weakSelf;
    if (!owner || !owner->_menu) return @[];
    return recordMenuChildren(owner->_menu->children, @[], fire, resolveImage);
  }];
  return [record makeMenuWithOptions:menuOptionsFor(root) children:@[deferred]
    preferredSize:menuPreferredSizeFor(root)];
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readContextMenu({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid context menu record"];
  [self configureMenu:*spec emit:emit];
}
- (void)configureMenu:(const peach_container::ContextMenu&)spec emit:(PeachContainerEmit)emit {
  const BOOL primaryAction = spec.primaryAction;
  const BOOL reusePrimaryMenu = primaryAction && _button.menu && !_displayedMenu && _menu && spec.menu &&
    (sameDeferredMenuShell(*_menu, *spec.menu) || *_menu == *spec.menu);
  _menu = spec.menu;
  _disabled = spec.disabled;
  _emit = emit;
  if (primaryAction) {
    if (_interaction && _trigger) { [_trigger removeInteraction:_interaction]; _interaction = nil; }
    if (!_button) {
      _button = PeachAcquireContextMenuButton();
      _button.owner = self;
    }
    if (!reusePrimaryMenu)
      _button.menu = [self primaryMenu];
    if (!_button.showsMenuAsPrimaryAction) _button.showsMenuAsPrimaryAction = YES;
    if (_button.enabled != !_disabled) _button.enabled = !_disabled;
    NSString* label = PeachRecordString(spec.accessibilityLabel);
    NSString* hint = PeachRecordString(spec.accessibilityHint);
    NSString* value = PeachRecordString(spec.accessibilityValue);
    NSString* identifier = PeachRecordString(spec.accessibilityIdentifier);
    if (!PeachEqualOptionalString(_button.accessibilityLabel, label)) _button.accessibilityLabel = label;
    if (!PeachEqualOptionalString(_button.accessibilityHint, hint)) _button.accessibilityHint = hint;
    if (!PeachEqualOptionalString(_button.accessibilityValue, value)) _button.accessibilityValue = value;
    if (!PeachEqualOptionalString(_button.accessibilityIdentifier, identifier)) _button.accessibilityIdentifier = identifier;
    const BOOL isAccessible = spec.accessibilityLabel.has_value();
    if (_button.isAccessibilityElement != isAccessible) _button.isAccessibilityElement = isAccessible;
  } else if (_button) {
    PeachRecycleContextMenuButton(_button);
    _button = nil;
  }
  if (!_button && _displayedMenu)
    [_displayedMenu updateVisibleMenuWithBlock:^UIMenu*(UIMenu*) { return [self menu]; }];
}
- (void)child:(peach_node)node { _child = node; }
- (void)attachToView:(UIView*)view table:(UITableView*)table {
  if (_trigger == view && _table == table) return;
  [self unmount];
  _trigger = view;
  if (!view) return;
  _table = table;
  if (table) {
    objc_setAssociatedObject(view, &kTableContextMenu, self, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  } else {
    _interaction = [[UIContextMenuInteraction alloc] initWithDelegate:self];
    [view addInteraction:_interaction];
  }
}
- (UIContextMenuConfiguration*)tableConfiguration {
  // a drawn table row keeps its trigger off screen until the menu starts
  UIContextMenuConfiguration* configuration = [self configurationInScene:(_trigger.window ?: _table.window).windowScene];
  if (configuration) {
    [self removeTablePreviewBacking];
    objc_setAssociatedObject(configuration, &kTableContextMenu, self, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  return configuration;
}
- (void)removeTablePreviewBacking {
  [_tablePreviewBacking removeFromSuperview];
  _tablePreviewBacking = nil;
}
- (UITargetedPreview*)preview {
  UIView* trigger = _trigger;
  if (!trigger.window) {
#if defined(__wasm__)
    return nil;
#else
    // a drawn row keeps its trigger off screen, and moving it on screen would cancel the touch,
    // so the menu lifts a picture of it
    CGRect rect = trigger.bounds;
    CALayer* drawing = PeachDrawnRowShowing(trigger.layer, &rect);
    UIView* drawn = (UIView*)drawing.delegate;
    if (!drawn.window) return nil;
    UIView* lifted = [[UIView alloc] initWithFrame:(CGRect){CGPointZero, rect.size}];
    // the platter UIKit moves a live trigger into is elevated
    lifted.traitOverrides.userInterfaceLevel = UIUserInterfaceLevelElevated;
    UIColor* color = trigger.backgroundColor;
    lifted.backgroundColor = color && CGColorGetAlpha(color.CGColor) >= 1 ? color : UIColor.systemBackgroundColor;
    UIGraphicsImageRendererFormat* format = [UIGraphicsImageRendererFormat preferredFormat];
    format.scale = drawing.contentsScale;
    format.opaque = NO;
    UIImage* image = [[[UIGraphicsImageRenderer alloc] initWithSize:rect.size format:format]
      imageWithActions:^(UIGraphicsImageRendererContext* context) { [trigger.layer renderInContext:context.CGContext]; }];
    UIImageView* content = [[UIImageView alloc] initWithImage:image];
    content.frame = lifted.bounds;
    [lifted addSubview:content];
    UIPreviewTarget* target = [[UIPreviewTarget alloc] initWithContainer:drawn center:CGPointMake(CGRectGetMidX(rect), CGRectGetMidY(rect))];
    return [[UITargetedPreview alloc] initWithView:lifted parameters:[UIPreviewParameters new] target:target];
#endif
  }
  UIColor* color = trigger.backgroundColor;
  if (!_tablePreviewBacking && (!color || CGColorGetAlpha(color.CGColor) < 1)) {
    // uikit's clear platter picks up text from rows under its displaced preview.
    UIView* backing = [[UIView alloc] initWithFrame:trigger.bounds];
    backing.backgroundColor = UIColor.systemBackgroundColor;
    backing.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    backing.userInteractionEnabled = NO;
    [trigger insertSubview:backing atIndex:0];
    _tablePreviewBacking = backing;
  }
  return [[UITargetedPreview alloc] initWithView:trigger];
}
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  _trigger = [views viewForNode:_child];
  if (_button.superview != container) [container addSubview:_button];
  _button.frame = container.bounds;
  if (_trigger.superview != _button) [_button addSubview:_trigger];
  if (!CGRectEqualToRect(_trigger.frame, _button.bounds)) _trigger.frame = _button.bounds;
}
- (BOOL)ownsView:(UIView*)view { return view == _trigger; }
- (void)sceneWillDeactivate:(NSNotification*)notification {
  [_displayedMenu dismissMenu];
}
- (void)stopObservingDisplayedMenu {
  if (!_displayedMenu) return;
  [NSNotificationCenter.defaultCenter removeObserver:self name:UISceneWillDeactivateNotification object:nil];
  _displayedMenu = nil;
}
+ (BOOL)hasSettlingPress { return gSettlingContextMenuCount > 0; }
- (void)setSettling:(BOOL)settling {
  if (_settling == settling) return;
  _settling = settling;
  if (settling) ++gSettlingContextMenuCount;
  else if (gSettlingContextMenuCount) --gSettlingContextMenuCount;
}
- (void)dealloc { [self setSettling:NO]; }
- (void)unmount {
  [self setSettling:NO];
  [_displayedMenu dismissMenu];
  [self stopObservingDisplayedMenu];
  if (_table && objc_getAssociatedObject(_trigger, &kTableContextMenu) == self)
    objc_setAssociatedObject(_trigger, &kTableContextMenu, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  _table = nil;
  if (_interaction) [_trigger removeInteraction:_interaction];
  if (_button) [_trigger removeFromSuperview];
  [_button removeFromSuperview];
  _interaction = nil;
  _trigger = nil;
  [self removeTablePreviewBacking];
}
- (void)detach {
  [self unmount];
  PeachRecycleContextMenuButton(_button);
  _button = nil;
  _emit = nil;
}
- (UIContextMenuConfiguration*)contextMenuInteraction:(UIContextMenuInteraction*)interaction configurationForMenuAtLocation:(CGPoint)location {
#if !defined(__wasm__)
  UIView* view = interaction.view;
  if (PeachRangeTextAtPoint([view hitTest:location withEvent:nil], view, location)) return nil;
#endif
  _pressLayout = PeachLayoutOf(interaction.view);
  return [self configurationInScene:interaction.view.window.windowScene];
}
- (UIContextMenuConfiguration*)configurationInScene:(UIScene*)scene {
  if (_disabled || !scene || scene.activationState != UISceneActivationStateForegroundActive) return nil;
  _selected = NO;
  if (_emit) _emit(@"willCreate", @{});
  __weak PeachContextMenu* weakSelf = self;
  return [UIContextMenuConfiguration configurationWithIdentifier:nil previewProvider:nil actionProvider:^UIMenu*(NSArray<UIMenuElement*>*) {
    return [weakSelf menu];
  }];
}
- (void)contextMenuInteraction:(UIContextMenuInteraction*)interaction willDisplayMenuForConfiguration:(UIContextMenuConfiguration*)configuration animator:(id<UIContextMenuInteractionAnimating>)animator {
  _displayedMenu = interaction;
#if TARGET_OS_SIMULATOR && !defined(__wasm__)
  if (PeachSimulatorTestActive(interaction.view))
    PeachSimulatorTestMenu(interaction.view, [self menu].children);
#endif
  UIScene* scene = interaction.view.window.windowScene;
  __weak PeachContextMenu* weakSelf = self;
  if (scene && scene.activationState == UISceneActivationStateForegroundActive) {
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(sceneWillDeactivate:)
      name:UISceneWillDeactivateNotification object:scene];
  } else {
    // uikit can accept a hold while active and start presenting after the scene deactivates.
    dispatch_async(dispatch_get_main_queue(), ^{
      PeachContextMenu* owner = weakSelf;
      if (owner && owner->_displayedMenu == interaction) [interaction dismissMenu];
    });
  }
  _selected = NO;
  PeachCancelAllTouchesContainingView(_trigger ?: _button);
  if (_emit) _emit(@"willShow", @{});
  [animator addCompletion:^{ PeachContextMenu* owner = weakSelf; if (owner && owner->_emit) owner->_emit(@"didShow", @{}); }];
}
- (void)contextMenuInteraction:(UIContextMenuInteraction*)interaction willEndForConfiguration:(UIContextMenuConfiguration*)configuration animator:(id<UIContextMenuInteractionAnimating>)animator {
  // uikit also ends the interaction when a tap lifts before any menu shows; that touch is still a tap.
  const BOOL displayed = _displayedMenu == interaction;
#if TARGET_OS_SIMULATOR && !defined(__wasm__)
  if (displayed) PeachSimulatorTestMenu(interaction.view, nil);
#endif
  if (displayed) [self stopObservingDisplayedMenu];
  const BOOL cancelled = !_selected;
  if (displayed) PeachCancelAllTouchesContainingView(_trigger ?: _button);
  __weak PeachContextMenu* weakSelf = self;
  UIView* tablePreviewBacking = _tablePreviewBacking;
  if (_emit) { _emit(@"willHide", @{}); if (cancelled) _emit(@"willCancel", @{}); }
  void (^complete)(void) = ^{
    PeachContextMenu* owner = weakSelf;
    [tablePreviewBacking removeFromSuperview];
    if (owner && owner->_tablePreviewBacking == tablePreviewBacking) owner->_tablePreviewBacking = nil;
    if (owner && displayed) PeachCancelAllTouchesContainingView(owner->_trigger ?: owner->_button);
    if (owner && owner->_emit) { if (cancelled) owner->_emit(@"didCancel", @{}); owner->_emit(@"didHide", @{}); }
  };
  [self setSettling:!displayed && _trigger && !_table];
  [self settlePress];
  if (animator) [animator addCompletion:complete];
  else dispatch_async(dispatch_get_main_queue(), complete);
}
// a tap that lifts before the menu shows leaves uikit settling the press through
// a platter it sized when the press began, with the trigger itself hidden. a tap
// that changes the trigger's layout would show its new content cut to that old
// size, so the mount checks before committing each pass and the platter goes in
// the same transaction as the first change to any view in the trigger.
- (void)settlePress {
  if (!_settling) return;
  UIView* trigger = _trigger;
  NSMutableArray<UIView*>* platters = [NSMutableArray array];
  for (UIView* sibling in trigger.superview.subviews)
    if ([NSStringFromClass(sibling.class) isEqualToString:@"_UIGravityWellEffectAnchorView"]) [platters addObject:sibling];
  if (platters.count && [PeachLayoutOf(trigger) isEqualToArray:_pressLayout]) return;
  for (UIView* platter in platters) [platter removeFromSuperview];
  [self setSettling:NO];
}
@end

@implementation PeachPresentation {
  __weak UIView* _root;
  UIAlertController* _actionSheet;
  void (^_dismissed)(NSDictionary*);
}
- (instancetype)initWithRoot:(UIView*)root {
  self = [super init];
  if (self) _root = root;
  return self;
}
- (UIViewController*)presenter {
  UIViewController* controller = PeachContainingController(_root);
  while (controller.presentedViewController) controller = controller.presentedViewController;
  return controller;
}
- (void)anchor:(UIViewController*)controller options:(NSDictionary*)options {
  UIView* source = options[@"anchorView"] ?: _root;
  controller.popoverPresentationController.sourceView = source;
  controller.popoverPresentationController.sourceRect = source.bounds;
  if (options[@"tintColor"]) controller.view.tintColor = PeachProcessedColor(options[@"tintColor"]);
}
- (void)share:(NSDictionary*)options emit:(void (^)(NSDictionary*))emit {
  NSMutableArray* items = [NSMutableArray array];
  if (options[@"message"]) [items addObject:options[@"message"]];
  if (options[@"url"]) {
    NSURL* url = [NSURL URLWithString:options[@"url"]];
    if (!url) { emit(@{@"event": @"error", @"message": @"invalid share URL"}); return; }
    [items addObject:url];
  }
  UIActivityViewController* controller = [[UIActivityViewController alloc] initWithActivityItems:items applicationActivities:nil];
  if (options[@"subject"]) [controller setValue:options[@"subject"] forKey:@"subject"];
  controller.excludedActivityTypes = options[@"excludedActivityTypes"];
  controller.completionWithItemsHandler = ^(UIActivityType type, BOOL completed, NSArray*, NSError* error) {
    emit(error ? @{@"event": @"error", @"message": error.localizedDescription} :
      @{@"event": @"shared", @"completed": @(completed), @"activityType": type ?: NSNull.null});
  };
  [self anchor:controller options:options];
  [[self presenter] presentViewController:controller animated:YES completion:nil];
}
- (void)actionSheet:(NSDictionary*)options emit:(void (^)(NSDictionary*))emit {
  UIAlertController* sheet = [UIAlertController alertControllerWithTitle:options[@"title"] message:options[@"message"] preferredStyle:UIAlertControllerStyleActionSheet];
  NSString* interface = options[@"userInterfaceStyle"];
  sheet.overrideUserInterfaceStyle = [interface isEqualToString:@"dark"] ? UIUserInterfaceStyleDark :
    [interface isEqualToString:@"light"] ? UIUserInterfaceStyleLight : UIUserInterfaceStyleUnspecified;
  id destructive = options[@"destructiveButtonIndex"];
  NSArray* destructiveIndices = [destructive isKindOfClass:NSArray.class] ? destructive : destructive ? @[destructive] : @[];
  __weak PeachPresentation* weakSelf = self;
  [options[@"options"] enumerateObjectsUsingBlock:^(NSString* title, NSUInteger index, BOOL*) {
    const UIAlertActionStyle style = options[@"cancelButtonIndex"] && [options[@"cancelButtonIndex"] unsignedIntegerValue] == index ? UIAlertActionStyleCancel :
      [destructiveIndices containsObject:@(index)] ? UIAlertActionStyleDestructive : UIAlertActionStyleDefault;
    UIAlertAction* action = [UIAlertAction actionWithTitle:title style:style handler:^(UIAlertAction*) {
      PeachPresentation* owner = weakSelf;
      if (owner) { owner->_actionSheet = nil; owner->_dismissed = nil; }
      emit(@{@"event": @"selected", @"index": @(index)});
    }];
    action.enabled = ![options[@"disabledButtonIndices"] containsObject:@(index)];
    [sheet addAction:action];
  }];
  _actionSheet = sheet;
  _dismissed = emit;
  [self anchor:sheet options:options];
  [[self presenter] presentViewController:sheet animated:YES completion:nil];
}
- (void)dismissActionSheet {
  [_actionSheet dismissViewControllerAnimated:YES completion:nil];
  _actionSheet = nil;
  if (_dismissed) _dismissed(@{@"event": @"dismissed"});
  _dismissed = nil;
}
@end

@implementation PeachMenu {
  OneNativeMenuView* _view;
  UIView* _trigger;
  NSString* _triggerIdentifier;
  UIView* _preview;
  NSMutableArray<NSNumber*>* _children;
  std::optional<peach_container::NativeMenu> _spec;
  PeachContainerEmit _emit;
}
- (instancetype)init {
  self = [super init];
  if (self) {
    _view = [PEACH_SWIFTUI_CLASS(OneNativeMenuView, @"PeachOneControls.OneNativeMenuView") new];
    _children = [NSMutableArray array];
    __weak PeachMenu* weakSelf = self;
    _view.onAction = ^(NSString* identifier) { [weakSelf event:@"action" payload:@{@"id": identifier}]; };
    _view.onPrimaryAction = ^{ [weakSelf event:@"primaryAction" payload:@{@"kind": @"primary"}]; };
    _view.onValueChange = ^(NSString* identifier, BOOL value, NSInteger index, NSInteger count, NSInteger revision) {
      [weakSelf event:@"valueChange" payload:@{@"id": identifier, @"value": @(value), @"sourceIndex": @(index),
        @"eventCount": @(count), @"revision": @(revision)}];
    };
    _view.onPickerChange = ^(NSString* identifier, NSString* value, NSInteger count, NSInteger revision) {
      [weakSelf event:@"pickerChange" payload:@{@"id": identifier, @"value": value,
        @"eventCount": @(count), @"revision": @(revision)}];
    };
  }
  return self;
}
- (void)event:(NSString*)event payload:(NSDictionary*)payload { if (_emit) _emit(event, payload); }
- (void)updateTriggerAccessibilityIdentifier {
  if (_spec && _spec->presentation == "contextMenu") return;
  UIView* button = _view.subviews.firstObject;
  if ([button isKindOfClass:UIButton.class] &&
      button.accessibilityIdentifier != _triggerIdentifier &&
      ![button.accessibilityIdentifier isEqualToString:_triggerIdentifier])
    button.accessibilityIdentifier = _triggerIdentifier;
}
// OneNativeMenuView takes its items as the payload Fabric's OneNativeMenuPayload builds
static NSArray<NSDictionary*>* menuPayload(const std::vector<peach_container::NativeMenuItem>& items) {
  NSMutableArray<NSDictionary*>* payload = [NSMutableArray arrayWithCapacity:items.size()];
  for (const auto& item : items) {
    NSMutableArray<NSNumber*>* values = item.values.empty() ? nil : [NSMutableArray arrayWithCapacity:item.values.size()];
    for (const bool value : item.values) [values addObject:@(value)];
    [payload addObject:@{@"parentId": PeachRecordString(item.parentId), @"type": PeachRecordString(item.type),
      @"id": PeachRecordString(item.id), @"title": PeachRecordString(item.title),
      @"systemImage": PeachRecordString(item.systemImage), @"role": PeachRecordString(item.role),
      @"disabled": @(item.disabled), @"hidden": @(item.hidden), @"help": PeachRecordString(item.help),
      @"controlGroupStyle": PeachRecordString(item.controlGroupStyle), @"values": values ?: @[],
      @"selection": PeachRecordString(item.selection), @"menuOrder": PeachRecordString(item.menuOrder),
      @"menuActionDismissBehavior": PeachRecordString(item.menuActionDismissBehavior)}];
  }
  return payload;
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readNativeMenu({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid menu record"];
  if (!_spec || _spec->items != spec->items) [_view configureItems:menuPayload(spec->items)];
  _spec = std::move(spec);
  _triggerIdentifier = PeachRecordString(_spec->testID);
  _emit = emit;
  [_view configure:PeachRecordString(_spec->triggerLabel) disabled:_spec->disabled
    hasPrimaryAction:_spec->hasPrimaryAction menuOrder:PeachRecordString(_spec->menuOrder)
    menuActionDismissBehavior:PeachRecordString(_spec->menuActionDismissBehavior)
    presentation:PeachRecordString(_spec->presentation)
    acknowledgedEvent:NSInteger(_spec->acknowledgedEvent)
    pickerAcknowledgedEvent:NSInteger(_spec->pickerAcknowledgedEvent) revision:NSInteger(_spec->revision)];
  [self updateTriggerAccessibilityIdentifier];
}
- (void)child:(peach_node)node { [_children addObject:@(node)]; }
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  NSAssert(_children.count == 1 || (_children.count == 2 && _spec && _spec->presentation == "contextMenu"),
    @"a menu requires a trigger and may have a context menu preview");
  UIView* trigger = [views viewForNode:_children.firstObject.unsignedLongLongValue];
  UIView* preview = _children.count == 2 ? [views viewForNode:_children[1].unsignedLongLongValue] : nil;
  [_children removeAllObjects];
  if (_trigger != trigger) {
    if (_trigger) [_view unmountTrigger:_trigger];
    _trigger = trigger;
    [_view mountTrigger:trigger];
    [self updateTriggerAccessibilityIdentifier];
  }
  if (_preview != preview) {
    if (_preview) [_view unmountPreview:_preview];
    _preview = preview;
    if (preview) [_view mountPreview:preview];
  }
  if (_view.superview != container) [container addSubview:_view];
  if (!CGRectEqualToRect(_view.frame, container.bounds)) _view.frame = container.bounds;
}
- (BOOL)ownsView:(UIView*)view { return view == _trigger; }
- (void)detach {
  [_view reset];
  [_view removeFromSuperview];
  _trigger = nil; _preview = nil;
  _emit = nil;
}
- (void)dealloc { [self detach]; }
@end
