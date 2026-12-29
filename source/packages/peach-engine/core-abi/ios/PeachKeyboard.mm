#import "PeachKeyboard.h"
#import "PeachScroll.h"
#include "../native/PeachModuleRegistry.h"
#include <cmath>

namespace peach {
namespace {
namespace jsi = facebook::jsi;
class KeyboardObserver final : public jsi::HostObject {
  __weak PeachKeyboard* keyboard_;
public:
  explicit KeyboardObserver(PeachKeyboard* keyboard) : keyboard_(keyboard) {}
  jsi::Value get(jsi::Runtime& runtime, const jsi::PropNameID& property) override {
    const auto name = property.utf8(runtime);
    const bool add = name == "addListener";
    if (!add && name != "removeListeners") return jsi::Value::undefined();
    __weak PeachKeyboard* keyboard = keyboard_;
    return jsi::Function::createFromHostFunction(runtime, property, 1,
      [keyboard, add](jsi::Runtime& runtime, const jsi::Value&, const jsi::Value* args, size_t count) {
        if (count != 1 || (add ? !args[0].isString() : !args[0].isNumber()))
          throw jsi::JSError(runtime, "invalid keyboard listener argument");
        const double listeners = add ? 1 : args[0].getNumber();
        if (!std::isfinite(listeners) || listeners < 0 || std::floor(listeners) != listeners || listeners > INT32_MAX)
          throw jsi::JSError(runtime, "keyboard listener count must be a nonnegative integer");
        [keyboard listenersChanged:NSInteger(add ? listeners : -listeners)];
        return jsi::Value::undefined();
      });
  }
};
}
void installKeyboard(jsi::Runtime& runtime, PeachKeyboard* keyboard) {
  registerNativeModule(runtime, "KeyboardObserver", std::make_shared<KeyboardObserver>(keyboard));
}
}

@interface PeachKeyboard ()
- (void)trackingChanged;
- (void)followKeyboard;
- (void)pullStartedAt:(CGPoint)point;
- (void)pullEnded;
@end

// uikit holds the keyboard top at finger + keyboardDismissPadding once an interactive dismissal
// starts, so a pull that begins inside the padded band would snap the keyboard down on its first
// move. this watches every touch in the root without taking part in recognition, so the padding
// can be fitted to where the finger went down before any scroll pan reads it.
@interface PeachKeyboardPullObserver : UIGestureRecognizer <UIGestureRecognizerDelegate>
@property(nonatomic, weak) PeachKeyboard* owner;
@end
@implementation PeachKeyboardPullObserver
- (instancetype)init {
  self = [super initWithTarget:nil action:nil];
  if (!self) return nil;
  self.cancelsTouchesInView = NO;
  self.delaysTouchesBegan = NO;
  self.delaysTouchesEnded = NO;
  self.delegate = self;
  return self;
}
- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  if (event.allTouches.count == touches.count) [self.owner pullStartedAt:[touches.anyObject locationInView:self.view]];
}
- (void)settle:(NSSet<UITouch*>*)touches event:(UIEvent*)event {
  for (UITouch* touch in event.allTouches)
    if (![touches containsObject:touch] && touch.phase != UITouchPhaseEnded && touch.phase != UITouchPhaseCancelled) return;
  [self.owner pullEnded];
  self.state = UIGestureRecognizerStateFailed;
}
- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event { [self settle:touches event:event]; }
- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event { [self settle:touches event:event]; }
- (BOOL)canPreventGestureRecognizer:(UIGestureRecognizer*)other { return NO; }
- (BOOL)canBePreventedByGestureRecognizer:(UIGestureRecognizer*)other { return NO; }
- (BOOL)gestureRecognizer:(UIGestureRecognizer*)gesture shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer*)other {
  return YES;
}
@end

@interface PeachKeyboardTrackingView : UIView
@property(nonatomic, weak) PeachKeyboard* owner;
@end
@implementation PeachKeyboardTrackingView
- (void)setFrame:(CGRect)frame {
  if (!CGRectEqualToRect(self.frame, frame)) [self setNeedsLayout];
  [super setFrame:frame];
}
- (void)setCenter:(CGPoint)center {
  if (!CGPointEqualToPoint(self.center, center)) [self setNeedsLayout];
  [super setCenter:center];
}
- (void)setBounds:(CGRect)bounds {
  if (!CGRectEqualToRect(self.bounds, bounds)) [self setNeedsLayout];
  [super setBounds:bounds];
}
- (void)layoutSubviews {
  [super layoutSubviews];
  // autolayout can set center and bounds separately while resolving the same guide frame.
  [self.owner trackingChanged];
}
@end

@implementation PeachKeyboard {
  __weak UIView<UITextInput>* _input;
  __weak UIView<UITextInput>* _lastInput;
  NSMapTable<UIScrollView*, NSNumber*>* _insets;
  CGRect _keyboard;
  NSInteger _listeners;
  __weak UIView* _root;
  PeachKeyboardTrackingView* _tracking;
  PeachKeyboardPullObserver* _pull;
  CGRect _pushed;
  CGFloat _shownHeight;
  CGFloat _dismissPadding;
  BOOL _mounting;
  NSArray<NSLayoutConstraint*>* _resting;
  BOOL _followsKeyboard;
}
- (instancetype)init {
  self = [super init];
  if (!self) return nil;
  _insets = [NSMapTable weakToStrongObjectsMapTable];
  for (NSString* name in @[UIKeyboardWillShowNotification, UIKeyboardDidShowNotification,
      UIKeyboardWillHideNotification, UIKeyboardDidHideNotification,
      UIKeyboardWillChangeFrameNotification, UIKeyboardDidChangeFrameNotification])
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(keyboardChanged:) name:name object:nil];
  for (NSString* name in @[UITextFieldTextDidBeginEditingNotification, UITextViewTextDidBeginEditingNotification])
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(followKeyboard) name:name object:nil];
  return self;
}
- (void)dealloc {
  [_tracking removeFromSuperview];
  [NSNotificationCenter.defaultCenter removeObserver:self];
  [self restore];
}
- (void)bindCore:(peach_core*)core root:(UIView*)root {
  if (_core == core && _root == root) return;
  [self restore];
  [_tracking removeFromSuperview]; _tracking = nil; _resting = nil;
  [_pull.view removeGestureRecognizer:_pull]; _pull = nil;
  _core = core; _root = root; _shownHeight = 0; _pushed = CGRectNull;
  if (!core || !root) return;
  _tracking = [PeachKeyboardTrackingView new];
  _tracking.owner = self;
  _tracking.userInteractionEnabled = NO;
  _tracking.translatesAutoresizingMaskIntoConstraints = NO;
  [root addSubview:_tracking];
  // the keyboard layout guide loads the text input frameworks, so until a keyboard can show the
  // tracking view rests where the guide puts a hidden keyboard.
  _resting = @[
    [_tracking.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
    [_tracking.topAnchor constraintEqualToAnchor:root.bottomAnchor],
    [_tracking.widthAnchor constraintEqualToAnchor:root.widthAnchor],
    [_tracking.heightAnchor constraintEqualToConstant:0]];
  [NSLayoutConstraint activateConstraints:_resting];
  if (_followsKeyboard) [self followKeyboard];
  [root setNeedsLayout];
}
- (void)followKeyboard {
  _followsKeyboard = YES;
  UIView* root = _root;
  if (!_resting || !root) return;
  [NSLayoutConstraint deactivateConstraints:_resting];
  _resting = nil;
  UIKeyboardLayoutGuide* guide = root.keyboardLayoutGuide;
  guide.followsUndockedKeyboard = YES;
  guide.usesBottomSafeArea = NO;
  guide.keyboardDismissPadding = _dismissPadding;
  [NSLayoutConstraint activateConstraints:@[
    [_tracking.leadingAnchor constraintEqualToAnchor:guide.leadingAnchor],
    [_tracking.topAnchor constraintEqualToAnchor:guide.topAnchor],
    [_tracking.widthAnchor constraintEqualToAnchor:guide.widthAnchor],
    [_tracking.heightAnchor constraintEqualToAnchor:guide.heightAnchor]]];
  [self syncPullObserver];
}
// an accessory that draws nothing, like keyboard-controller's swipe area extender, widens the
// keyboard's touch area but is not part of the keyboard anyone sees.
- (CGFloat)invisibleAccessory {
  UIView* accessory = _input.inputAccessoryView;
  if (!accessory.window || !_root.window || accessory.userInteractionEnabled || accessory.subviews.count ||
      CGColorGetAlpha(accessory.backgroundColor.CGColor) > 0) return 0;
  const CGRect rect = [accessory convertRect:accessory.bounds toView:_root];
  return rect.size.height > 0 && CGRectGetMaxY(rect) > CGRectGetMinY(_tracking.frame) + 0.5 ? rect.size.height : 0;
}
// the core takes the guide's final frame from inside UIKit's keyboard animation and mounts at
// once, so everything placed from it moves with the keyboard's own animation in the same frames.
- (void)trackingChanged {
  if (!_core || !_root.window || _mounting) return;
  const CGFloat accessory = [self invisibleAccessory];
  CGRect frame = CGRectIntersection(_root.bounds, _tracking.frame);
  if (!CGRectIsNull(frame)) {
    const CGFloat hidden = MIN(accessory, frame.size.height);
    frame.origin.y += hidden;
    frame.size.height -= hidden;
  }
  if (CGRectIsNull(frame) || CGRectIsEmpty(frame)) frame = CGRectMake(0, _root.bounds.size.height, _root.bounds.size.width, 0);
  if (CGRectEqualToRect(frame, _pushed)) return;
  _pushed = frame;
  if (_shownHeight <= 0 && frame.size.height > 0) _shownHeight = frame.size.height;
  const peach_rect rect{frame.origin.x, frame.origin.y, frame.size.width, frame.size.height};
  const double progress = _shownHeight > 0 ? MIN(1, MAX(0, frame.size.height / _shownHeight)) : 0;
  if (peach_keyboard_update(_core, &rect, progress) != PEACH_OK)
    [NSException raise:NSInternalInconsistencyException format:@"the core rejected the keyboard frame"];
  if (!self.mount) return;
  CAPropertyAnimation* motion = nil;
  if (UIView.inheritedAnimationDuration > 0)
    for (NSString* key in _tracking.layer.animationKeys.reverseObjectEnumerator) {
      CAAnimation* animation = [_tracking.layer animationForKey:key];
      if (![animation isKindOfClass:CAPropertyAnimation.class]) continue;
      NSString* path = static_cast<CAPropertyAnimation*>(animation).keyPath;
      if ([path isEqualToString:@"position"] || [path isEqualToString:@"bounds.size"]) {
        motion = static_cast<CAPropertyAnimation*>(animation);
        break;
      }
    }
  _mounting = YES;
  self.mount(motion);
  _mounting = NO;
}
- (void)contribution:(CGFloat)amount scroll:(UIScrollView*)scroll {
  const CGFloat previous = [_insets objectForKey:scroll].doubleValue;
  if (previous == amount) return;
  [_insets setObject:@(amount) forKey:scroll];
  if ([scroll isKindOfClass:PeachScrollView.class]) {
    static_cast<PeachScrollView*>(scroll).keyboardInset = amount;
    return;
  }
  UIEdgeInsets content = scroll.contentInset, indicators = scroll.verticalScrollIndicatorInsets;
  content.bottom += amount - previous;
  indicators.bottom += amount - previous;
  scroll.contentInset = content;
  scroll.verticalScrollIndicatorInsets = indicators;
}
- (void)restore {
  for (UIScrollView* scroll in _insets.keyEnumerator.allObjects) [self contribution:0 scroll:scroll];
  [_insets removeAllObjects];
}
- (void)pullStartedAt:(CGPoint)point {
  if (_resting || _dismissPadding <= 0 || _pushed.size.height <= 0) return;
  const CGFloat gap = CGRectGetMinY(_pushed) - point.y;
  _root.keyboardLayoutGuide.keyboardDismissPadding = MAX(0, MIN(_dismissPadding, gap));
}
- (void)pullEnded {
  if (!_resting) _root.keyboardLayoutGuide.keyboardDismissPadding = _dismissPadding;
}
- (void)setDismissPadding:(CGFloat)padding {
  if (_dismissPadding == padding) return;
  _dismissPadding = padding;
  if (!_resting) {
    _root.keyboardLayoutGuide.keyboardDismissPadding = padding;
    [self syncPullObserver];
  }
}
- (void)syncPullObserver {
  UIView* root = _root;
  if (!root) return;
  if (_dismissPadding > 0) {
    if (!_pull) {
      _pull = [PeachKeyboardPullObserver new];
      _pull.owner = self;
    }
    if (!_pull.view) [root addGestureRecognizer:_pull];
  } else [_pull.view removeGestureRecognizer:_pull];
}
- (void)focus:(UIView<UITextInput>*)input dismissPadding:(CGFloat)padding {
  _input = input;
  _lastInput = input;
  [self setDismissPadding:padding];
  [self reveal];
}
- (void)blur:(UIView<UITextInput>*)input {
  if (_input != input) return;
  _input = nil;
  [self setDismissPadding:0];
  [self restore];
}
- (void)dismiss {
  UIWindow* window = self.window;
  UIView* input = _input;
  UIView* editingHost = input.window == window && input.isFirstResponder ? input : window;
  [editingHost endEditing:YES];
}
- (CGRect)frame { return _pushed.size.height > 0 ? _pushed : CGRectZero; }
- (void)refocus {
  UIView<UITextInput>* input = _lastInput;
  if (!input.window) return;
  // an interactive dismissal can hide the keyboard while leaving the responder focused.
  if (input.isFirstResponder) {
    if (!CGRectIsEmpty(self.frame)) return;
    [input reloadInputViews];
  }
  [input becomeFirstResponder];
}
- (void)listenersChanged:(NSInteger)delta { _listeners = MAX(0, _listeners + delta); }
- (void)keyboardChanged:(NSNotification*)notification {
  NSDictionary* info = notification.userInfo;
  const BOOL transitioning = [notification.name isEqualToString:UIKeyboardWillShowNotification] ||
    [notification.name isEqualToString:UIKeyboardWillHideNotification] ||
    [notification.name isEqualToString:UIKeyboardWillChangeFrameNotification];
  if (transitioning) {
    UIWindow* window = _root.window;
    const CGRect screen = [info[UIKeyboardFrameEndUserInfoKey] CGRectValue];
    // scene focus can announce a hidden keyboard before the first edit.
    if (!_followsKeyboard && (!window || !CGRectIsEmpty(CGRectIntersection(window.screen.coordinateSpace.bounds, screen))))
      [self followKeyboard];
    if (window) {
      const CGRect frame = [_root convertRect:[window convertRect:screen fromCoordinateSpace:window.screen.coordinateSpace]
        fromView:window];
      const CGRect covered = CGRectIntersection(_root.bounds, frame);
      const CGFloat shown = CGRectIsNull(covered) ? 0 : covered.size.height - [self invisibleAccessory];
      if (shown > 0) _shownHeight = shown;
    }
  }
  if (_listeners && _core) {
    UIWindow* window = self.window ?: _input.window;
    const CGRect begin = [window convertRect:[info[UIKeyboardFrameBeginUserInfoKey] CGRectValue]
      fromCoordinateSpace:window.screen.coordinateSpace];
    const CGRect end = [window convertRect:[info[UIKeyboardFrameEndUserInfoKey] CGRectValue]
      fromCoordinateSpace:window.screen.coordinateSpace];
    const NSArray* names = @[UIKeyboardWillShowNotification, UIKeyboardDidShowNotification,
      UIKeyboardWillHideNotification, UIKeyboardDidHideNotification,
      UIKeyboardWillChangeFrameNotification, UIKeyboardDidChangeFrameNotification];
    const peach_keyboard_event event{{begin.origin.x, begin.origin.y, begin.size.width, begin.size.height},
      {end.origin.x, end.origin.y, end.size.width, end.size.height},
      [info[UIKeyboardAnimationDurationUserInfoKey] doubleValue] * 1000,
      static_cast<peach_keyboard_phase>([names indexOfObject:notification.name]),
      uint32_t([info[UIKeyboardAnimationCurveUserInfoKey] unsignedIntegerValue]),
      uint32_t([info[UIKeyboardIsLocalUserInfoKey] integerValue] == 1)};
    if (peach_keyboard_notify(_core, &event, CACurrentMediaTime() * 1000) != PEACH_OK)
      [NSException raise:NSInternalInconsistencyException format:@"the core rejected the keyboard event"];
  }
  if (![notification.name isEqualToString:UIKeyboardWillChangeFrameNotification] &&
      ![notification.name isEqualToString:UIKeyboardWillHideNotification]) return;
  _keyboard = [notification.name isEqualToString:UIKeyboardWillHideNotification]
    ? CGRectZero : [info[UIKeyboardFrameEndUserInfoKey] CGRectValue];
  const UIViewAnimationOptions curve = [info[UIKeyboardAnimationCurveUserInfoKey] unsignedIntegerValue] << 16;
  [UIView animateWithDuration:[info[UIKeyboardAnimationDurationUserInfoKey] doubleValue] delay:0
    options:curve | UIViewAnimationOptionBeginFromCurrentState | UIViewAnimationOptionAllowUserInteraction
    animations:^{ [self reveal]; } completion:nil];
}
- (void)reveal {
  UIView<UITextInput>* input = _input;
  UIWindow* window = input.window;
  if (!window) return [self restore];
  NSMutableSet<UIScrollView*>* ancestors = [NSMutableSet set];
  UIView* host = input.superview;
  CGRect target = CGRectNull;
  const CGRect keyboard = [window convertRect:_keyboard fromCoordinateSpace:window.screen.coordinateSpace];
  for (UIView* view = input.superview; view; view = view.superview) {
    if (![view isKindOfClass:UIScrollView.class]) continue;
    UIScrollView* scroll = static_cast<UIScrollView*>(view);
    if ([scroll isKindOfClass:PeachScrollView.class]) {
      if (!static_cast<PeachScrollView*>(scroll).adjustsKeyboardInsets) continue;
    } else if (!scroll.alwaysBounceVertical &&
        scroll.contentSize.height <= CGRectGetHeight(scroll.bounds)) {
      // uikit never moves a scroller with no vertical travel, like a horizontal pager, for the
      // keyboard; an inset would give it that travel and its pan would take vertical drags.
      continue;
    }
    [ancestors addObject:scroll];
    const CGRect port = [scroll convertRect:scroll.bounds toView:window];
    const CGRect covered = CGRectIntersection(port, keyboard);
    const CGFloat bottom = !CGRectIsNull(covered) && CGRectGetMaxY(covered) >= CGRectGetMaxY(port)
      ? covered.size.height : 0;
    const CGFloat old = [_insets objectForKey:scroll].doubleValue;
    const CGFloat base = scroll.contentInset.bottom - old;
    [self contribution:MAX(0, bottom - base) scroll:scroll];
    if (CGRectIsEmpty(_keyboard)) continue;
    if (CGRectIsNull(target)) {
      UITextRange* selection = input.selectedTextRange;
      UITextSelectionRect* rect = selection ? [input selectionRectsForRange:selection].firstObject : nil;
      target = rect ? rect.rect : host.bounds;
      if (rect && [input isKindOfClass:UITextField.class]) target.size.height += 15;
    }
    const CGRect field = [host convertRect:target toView:window];
    CGPoint offset = scroll.contentOffset;
    offset.y += MAX(0, CGRectGetMaxY(field) - CGRectGetMinY(keyboard));
    offset.y = MIN(MAX(-scroll.adjustedContentInset.top, offset.y),
      MAX(-scroll.adjustedContentInset.top, scroll.contentSize.height + scroll.adjustedContentInset.bottom - scroll.bounds.size.height));
    scroll.contentOffset = offset;
  }
  for (UIScrollView* scroll in _insets.keyEnumerator.allObjects)
    if (![ancestors containsObject:scroll]) { [self contribution:0 scroll:scroll]; [_insets removeObjectForKey:scroll]; }
}
@end
