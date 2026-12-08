#import "PeachKeyboardViews.h"
#import "One-Swift.h"
#import <objc/runtime.h>
#include "../../native/core/containers/keyboard_record.h"

// native lifecycle and view placement follow one/ios/Keyboard/views; observers and accessory containers are upstream swift.
@protocol PeachKeyboardBackdrop <NSObject>
- (instancetype)initWithFrame:(CGRect)frame style:(long long)style;
- (void)transitionToStyle:(long long)style;
@end

@interface PeachKeyboardHost : UIView
@property(nonatomic, copy) void (^mounted)(BOOL);
@property(nonatomic, copy) void (^windowChanged)(UIWindow*);
@property(nonatomic, copy) void (^resized)(CGSize);
@property(nonatomic, copy) void (^appearanceChanged)(UIUserInterfaceStyle);
@end
@implementation PeachKeyboardHost
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
  UIView* target = [super hitTest:point withEvent:event];
  return target == self ? nil : target;
}
- (void)willMoveToSuperview:(UIView*)view { [super willMoveToSuperview:view]; if (_mounted) _mounted(view != nil); }
- (void)didMoveToWindow { [super didMoveToWindow]; if (_windowChanged) _windowChanged(self.window); }
- (void)layoutSubviews { [super layoutSubviews]; if (_resized && self.window) _resized(self.window.bounds.size); }
- (void)traitCollectionDidChange:(UITraitCollection*)previous {
  [super traitCollectionDidChange:previous];
  if (_appearanceChanged && [previous hasDifferentColorAppearanceComparedToTraitCollection:self.traitCollection])
    _appearanceChanged(self.traitCollection.userInterfaceStyle);
}
@end

static UIScrollView* firstScroll(UIView* view) {
  for (UIView* child in view.subviews) {
    if ([child isKindOfClass:UIScrollView.class] && ![child isKindOfClass:UITextView.class]) return (UIScrollView*)child;
    UIScrollView* found = firstScroll(child);
    if (found) return found;
  }
  return nil;
}

static void removeSubclass(id object, NSString* prefix) {
  Class cls = object_getClass(object);
  if (cls && [NSStringFromClass(cls) hasPrefix:prefix]) object_setClass(object, class_getSuperclass(cls));
}

static void decorateScroll(UIScrollView* scroll, BOOL hitTest) {
  if (!scroll) return;
  Class original = object_getClass(scroll);
  const SEL selector = @selector(scrollRectToVisible:animated:);
  NSString* name = [@"PeachKeyboardNoScrollRect_" stringByAppendingString:NSStringFromClass(original)];
  BOOL installed = NO;
  for (Class cls = original; cls; cls = class_getSuperclass(cls))
    installed |= [NSStringFromClass(cls) hasPrefix:@"PeachKeyboardNoScrollRect_"];
  if (!installed) {
    Class subclass = NSClassFromString(name);
    if (!subclass) {
      subclass = objc_allocateClassPair(original, name.UTF8String, 0);
      class_addMethod(subclass, selector, imp_implementationWithBlock(^(UIScrollView* self, CGRect rect, BOOL animated) {}),
        method_getTypeEncoding(class_getInstanceMethod(original, selector)));
      objc_registerClassPair(subclass);
    }
    object_setClass(scroll, subclass);
  }
  UIView* container = scroll.superview;
  if (!hitTest || !container) return;
  original = object_getClass(container);
  for (Class cls = original; cls; cls = class_getSuperclass(cls))
    if ([NSStringFromClass(cls) hasPrefix:@"PeachKeyboardHitTest_"]) return;
  name = [@"PeachKeyboardHitTest_" stringByAppendingString:NSStringFromClass(original)];
  Class subclass = NSClassFromString(name);
  if (!subclass) {
    subclass = objc_allocateClassPair(original, name.UTF8String, 0);
    Method method = class_getInstanceMethod(original, @selector(hitTest:withEvent:));
    auto implementation = (UIView* (*)(id, SEL, CGPoint, UIEvent*))method_getImplementation(method);
    class_addMethod(subclass, @selector(hitTest:withEvent:), imp_implementationWithBlock(
      ^UIView*(UIView* self, CGPoint point, UIEvent* event) {
        UIView* result = implementation(self, @selector(hitTest:withEvent:), point, event);
        if (result == self) for (UIView* child in self.subviews)
          if ([child isKindOfClass:UIScrollView.class] && ![child isKindOfClass:UITextView.class]) return child;
        return result;
      }), method_getTypeEncoding(method));
    objc_registerClassPair(subclass);
  }
  object_setClass(container, subclass);
}

@implementation PeachKeyboardViews {
  NSString* _kind;
  PeachKeyboardHost* _view;
  PeachInputView* _content;
  UIView* _accessory;
  UIView<PeachKeyboardBackdrop>* _backdrop;
  NSMutableArray<NSNumber*>* _nodes;
  NSHashTable<UIView<UITextInput>*>* _attached;
  OneKCKeyboardMovementObserver* _keyboard;
  OneKCFocusedInputObserver* _input;
  PeachContainerEmit _emit;
  BOOL _hitTestWorkaround;
  CGSize _screen;
  BOOL _enabled;
  BOOL _transparent;
  BOOL _visible;
  NSString* _nativeID;
  NSNumber* _offset;
  NSInteger _synchronization;
  __weak UIScrollView* _scroll;
  __weak UIView* _scrollContainer;
}
- (instancetype)initWithKind:(NSString*)kind {
  if (!(self = [super init])) return nil;
  _kind = kind; _nodes = [NSMutableArray new]; _view = [PeachKeyboardHost new];
  _content = [PeachInputView new]; _attached = [NSHashTable weakObjectsHashTable];
  __weak PeachKeyboardViews* weakSelf = self;
  if ([kind isEqualToString:@"keyboardController"]) {
    _input = [[OneKCFocusedInputObserver alloc] initOnLayoutChangedHandler:^(NSDictionary* event) {
      NSMutableDictionary* payload = [event mutableCopy];
      for (UIView* parent = ((UIView*)OneKCBridge.currentResponder).superview; parent; parent = parent.superview)
        if ([parent isKindOfClass:UIScrollView.class] && ![parent isKindOfClass:UITextView.class]) {
          payload[@"parentScrollViewTarget"] = @(parent.tag); break;
        }
      [weakSelf emit:@"onFocusedInputLayoutChanged" payload:payload];
    } onTextChangedHandler:^(NSString* text) {
      [weakSelf emit:@"onFocusedInputTextChanged" payload:@{@"text": text}];
    } onSelectionChangedHandler:^(NSDictionary* event) {
      [weakSelf emit:@"onFocusedInputSelectionChanged" payload:event];
    } onFocusDidSet:^(NSDictionary* data) { [OneKCBridge emit:@"KeyboardController::focusDidSet" body:data]; }];
    _keyboard = [[OneKCKeyboardMovementObserver alloc] initWithHandler:
      ^(NSString* event, NSNumber* height, NSNumber* progress, NSNumber* duration, NSNumber* target) {
        PeachKeyboardViews* owner = weakSelf;
        if (!owner) return;
        [owner emit:event payload:@{@"height": height, @"progress": progress, @"duration": duration, @"target": target}];
        if ([event isEqualToString:@"onKeyboardMoveEnd"]) [OneKCBridge animationEnded:owner->_view.tag];
      } onNotify:^(NSString* event, NSDictionary* data) { [OneKCBridge emit:event body:data]; }
      onRequestAnimation:^{} onCancelAnimation:^{}];
    _view.mounted = ^(BOOL mounted) { [weakSelf observe:mounted]; };
    _view.windowChanged = ^(UIWindow* window) {
      PeachKeyboardViews* owner = weakSelf;
      if (owner && window) [owner->_keyboard.keyboardTrackingView attachToTopmostViewToWindow:window];
    };
    _view.resized = ^(CGSize size) {
      PeachKeyboardViews* owner = weakSelf;
      if (!owner || CGSizeEqualToSize(owner->_screen, size)) return;
      owner->_screen = size;
      [OneKCBridge emit:@"KeyboardController::windowDidResize" body:@{@"width": @(size.width), @"height": @(size.height)}];
    };
  } else if ([kind isEqualToString:@"keyboardGestureArea"]) {
    [OneKCBridge installResponderSwizzle];
    _view.mounted = ^(BOOL mounted) { [weakSelf updateOffset:mounted]; };
  } else if ([kind isEqualToString:@"keyboardBackground"]) {
    Class backdrop = NSClassFromString(@"UIKBBackdropView");
    _backdrop = (UIView<PeachKeyboardBackdrop>*)[(id<PeachKeyboardBackdrop>)[backdrop alloc] initWithFrame:CGRectZero
      style:_view.traitCollection.userInterfaceStyle == UIUserInterfaceStyleDark ? 2030 : 3901];
    _backdrop.layer.masksToBounds = YES;
    _backdrop.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    [_view addSubview:_backdrop];
    _view.clipsToBounds = YES;
    _view.appearanceChanged = ^(UIUserInterfaceStyle style) {
      PeachKeyboardViews* owner = weakSelf;
      if (owner) [owner->_backdrop transitionToStyle:style == UIUserInterfaceStyleDark ? 2030 : 3901];
    };
  } else if ([kind isEqualToString:@"keyboardExtender"]) {
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(focused:)
      name:UITextFieldTextDidBeginEditingNotification object:nil];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(focused:)
      name:UITextViewTextDidBeginEditingNotification object:nil];
  } else if ([kind isEqualToString:@"overKeyboard"]) {
    _view.mounted = ^(BOOL mounted) { if (!mounted) [weakSelf show:NO]; };
  }
  return self;
}
- (PeachInputView*)inputView {
  return [_kind isEqualToString:@"keyboardExtender"] || [_kind isEqualToString:@"overKeyboard"] ? _content : nil;
}
- (void)emit:(NSString*)event payload:(NSDictionary*)payload { if (_emit) _emit(event, payload); }
- (void)observe:(BOOL)mounted {
  if (mounted && _enabled) { [_input mount]; [_keyboard mount]; }
  else { [_input unmount]; [_keyboard unmount]; }
}
- (void)updateOffset:(BOOL)mounted {
  if (!_nativeID) return;
  [OneKCKeyboardOffsetProvider.shared removeOffsetForTextInputNativeID:_nativeID withTag:@(_view.tag)];
  if (mounted) [OneKCKeyboardOffsetProvider.shared setOffsetForTextInputNativeID:_nativeID offset:_offset withTag:@(_view.tag)];
}
- (void)detachAccessory {
  for (UIView<UITextInput>* input in _attached.allObjects) if (input.inputAccessoryView == _accessory) {
    if ([input isKindOfClass:UITextField.class]) ((UITextField*)input).inputAccessoryView = nil;
    else if ([input isKindOfClass:UITextView.class]) ((UITextView*)input).inputAccessoryView = nil;
    [input reloadInputViews];
  }
  [_attached removeAllObjects];
}
- (void)attachAccessory:(UIView*)input {
  if (![input isKindOfClass:UITextField.class] && ![input isKindOfClass:UITextView.class]) return;
  if (!_accessory) _accessory = [KeyboardExtenderContainerView
    createWithFrame:CGRectMake(0, 0, UIScreen.mainScreen.bounds.size.width, _content.subviews.firstObject.frame.size.height)
    contentView:_content transparent:_transparent];
  if ([input isKindOfClass:UITextField.class]) ((UITextField*)input).inputAccessoryView = _accessory;
  else ((UITextView*)input).inputAccessoryView = _accessory;
  [_attached addObject:(UIView<UITextInput>*)input];
  [input reloadInputViews];
}
- (void)focused:(NSNotification*)notification {
  if (_enabled) [self attachAccessory:notification.object]; else [self detachAccessory];
}
- (void)show:(BOOL)visible {
  if (_visible == visible) return;
  _visible = visible;
  if (visible) {
    UIWindow* window = OneKCBridge.topWindow;
    _content.frame = window.bounds;
    _content.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    [window addSubview:_content];
  } else [_content removeFromSuperview];
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readKeyboardView({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid keyboard view record"];
  _emit = [emit copy];
  _hitTestWorkaround = spec->applyWorkaroundForContentInsetHitTestBug;
  if ([_kind isEqualToString:@"keyboardGestureArea"]) [self updateOffset:NO];
  _view.tag = NSInteger(spec->tag);
  if ([_kind isEqualToString:@"keyboardController"]) {
    _enabled = spec->enabled.value_or(false);
    [self observe:_view.superview != nil];
    const NSInteger synchronization = NSInteger(spec->synchronization);
    if (synchronization != _synchronization) {
      _synchronization = synchronization;
      __weak PeachKeyboardViews* weakSelf = self;
      dispatch_async(dispatch_get_main_queue(), ^{
        PeachKeyboardViews* owner = weakSelf;
        if (!owner) return;
        [owner->_input syncUpLayout];
        [OneKCBridge emit:@"KeyboardController::layoutDidSynchronize" body:nil];
      });
    }
  } else if ([_kind isEqualToString:@"keyboardGestureArea"]) {
    NSString* nativeID = PeachRecordString(spec->textInputNativeID);
    _nativeID = nativeID.length ? nativeID : nil;
    _offset = @(spec->offset);
    [self updateOffset:YES];
  } else if ([_kind isEqualToString:@"keyboardExtender"]) {
    BOOL enabled = spec->enabled.value_or(false), transparent = spec->transparent;
    if (_transparent != transparent) {
      [self detachAccessory]; [_content removeFromSuperview]; _accessory = nil;
      _transparent = transparent;
    }
    if (!enabled) [self detachAccessory];
    _enabled = enabled;
    if (enabled) [self attachAccessory:(UIView*)OneKCBridge.currentResponder];
  } else if ([_kind isEqualToString:@"overKeyboard"]) [self show:spec->visible];
}
- (void)child:(peach_node)node { [_nodes addObject:@(node)]; }
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (_view.superview != container) [container insertSubview:_view atIndex:0];
  _view.frame = container.bounds;
  _backdrop.frame = _view.bounds;
  BOOL external = [_kind isEqualToString:@"keyboardExtender"] || [_kind isEqualToString:@"overKeyboard"];
  UIView* parent = external ? _content : _view;
  for (NSNumber* node in _nodes) {
    UIView* child = [views viewForNode:node.unsignedLongLongValue];
    if (child && child.superview != parent) [parent addSubview:child];
  }
  [_nodes removeAllObjects];
  if ([_kind isEqualToString:@"keyboardScrollDecorator"]) {
#if !TARGET_OS_MACCATALYST
    UIScrollView* scroll = firstScroll(_view);
    if (_scroll != scroll) {
      removeSubclass(_scroll, @"PeachKeyboardNoScrollRect_");
      removeSubclass(_scrollContainer, @"PeachKeyboardHitTest_");
      _scroll = scroll; _scrollContainer = scroll.superview;
    }
    decorateScroll(scroll, _hitTestWorkaround);
#endif
  }
  [_accessory setNeedsLayout];
}
- (BOOL)ownsView:(UIView*)view { return NO; }
- (void)detach {
  [self observe:NO]; [self updateOffset:NO]; [self detachAccessory]; [self show:NO];
  removeSubclass(_scroll, @"PeachKeyboardNoScrollRect_");
  removeSubclass(_scrollContainer, @"PeachKeyboardHitTest_");
  _scroll = nil; _scrollContainer = nil;
  [_view removeFromSuperview]; [_nodes removeAllObjects];
}
- (void)dealloc { [NSNotificationCenter.defaultCenter removeObserver:self]; [self detach]; }
@end
