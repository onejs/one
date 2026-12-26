#import "PeachGestures.h"
#import "PeachDiagnostics.h"
#import "PeachDrawnRow.h"
#import "PeachHitTest.h"
#import "PeachJSC.h"
#import "PeachMenu.h"
#import "PeachMount.h"
#import "PeachReactViewController.h"
#import "PeachScroll.h"
#import "PeachText.h"
#import "PeachTextSelection.h"
#import "PeachViewPool.h"
#import <UIKit/UIGestureRecognizerSubclass.h>
#import <objc/runtime.h>
#include "../core/core.h"
#include "../native/JscApiLock.h"
#include "../peach_core_layers.h"
#include "../peach_core_world.h"
#include <cstdio>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <string>
#include <cmath>

@implementation PeachProjectedInputView
@end

static BOOL isInputRootView(UIView* view) {
  if (!view) return NO;
  Class cls = object_getClass(view);
  if (cls == PeachBoxView.class) return NO;
  static auto* cache = new std::unordered_map<const void*, BOOL>();
  if (const auto it = cache->find((__bridge const void*)cls); it != cache->end()) return it->second;
  const BOOL conforms = [cls conformsToProtocol:@protocol(PeachInputRoot)];
  cache->emplace((__bridge const void*)cls, conforms);
  return conforms;
}

static BOOL isTextInputView(UIView* view) {
  if (!view) return NO;
  Class cls = object_getClass(view);
  if (cls == PeachBoxView.class) return NO;
  static auto* cache = new std::unordered_map<const void*, BOOL>();
  if (const auto it = cache->find((__bridge const void*)cls); it != cache->end()) return it->second;
  const BOOL conforms = [cls conformsToProtocol:@protocol(UITextInput)];
  cache->emplace((__bridge const void*)cls, conforms);
  return conforms;
}

UIView<PeachInputRoot>* PeachInputRootOf(UIView* view) {
  for (; view; view = view.superview)
    if (isInputRootView(view)) return (UIView<PeachInputRoot>*)view;
  return nil;
}

static CGPoint coreTouchOrigin(UIView<PeachInputRoot>* view, peach_core* core) {
  if (![view conformsToProtocol:@protocol(PeachInputProjection)]) return ((PeachInputView*)view).coreOrigin;
  // uikit has moved this subtree away from its original layout ancestors.
  const peach_node anchor = [(id<PeachInputProjection>)view inputOriginNode];
  CGPoint origin = CGPointZero;
  for (peach_node node = anchor; node;) {
    peach_mount_node record;
    if (peach_layers_node(core, peach_layers_id(node), &record) != PEACH_OK) break;
    origin.x += record.frame.x;
    origin.y += record.frame.y;
    if (node != anchor) {
      origin.x -= record.scroll_x;
      origin.y -= record.scroll_y;
    }
    node = record.parent;
  }
  return origin;
}

static char association;
static uint64_t eventSequence;
static NSHashTable<PeachGestures*>* activeGestures;
void PeachBeginGestureEvent(void) { ++eventSequence; }

// bit 0: content view forwards delayed touches to PeachDeliverViewTouches;
// bit 1: a UIControl consumes them, so only CSS :active highlight still delays.
static uint8_t delaysContentTouches(UIView* target, bool onField) {
  bool control = false;
  for (UIView* view = target; view; view = view.superview) {
    if (!onField && [view isKindOfClass:UIControl.class]) control = true;
    if (![view isKindOfClass:UIScrollView.class]) continue;
    UIScrollView* scroll = static_cast<UIScrollView*>(view);
    if (scroll.scrollEnabled) return scroll.delaysContentTouches ? (control ? 2u : 1u) : 0u;
  }
  return 0u;
}

// a view by its own testID, else its class inside the nearest testID above it
static NSString* PeachTapViewName(UIView* view) {
  if (view.accessibilityIdentifier.length) return [@"#" stringByAppendingString:view.accessibilityIdentifier];
  for (UIView* up = view.superview; up; up = up.superview)
    if (up.accessibilityIdentifier.length)
      return [NSString stringWithFormat:@"%@ in #%@", NSStringFromClass(view.class), up.accessibilityIdentifier];
  return NSStringFromClass(view.class);
}

static UIView* textInput(UIView* view) {
  for (; view; view = view.superview)
    if (isTextInputView(view)) return view;
  return nil;
}

static UIView* textInputForTouch(UITouch* touch) {
  UIView* touchView = touch.view;
  if (UIView* input = textInput(touchView)) return input;
  for (UIGestureRecognizer* recognizer in touch.gestureRecognizers) {
    UIView* view = recognizer.view;
    if (!view || view == touchView) continue;
    if (UIView* input = textInput(view); input.isFirstResponder) return input;
  }
  return nil;
}

// uikit's own long press and pan thresholds
static constexpr NSTimeInterval kFieldHold = 0.5;
static constexpr CGFloat kFieldSlop = 10;

static BOOL isTextGesture(UIGestureRecognizer* recognizer, UIView* input) {
  if (!input) return NO;
  if ([recognizer.view isDescendantOfView:input]) return YES;
  if (!input.isFirstResponder) return NO;
  for (id<UIInteraction> interaction in input.interactions)
    if ([interaction isKindOfClass:UITextInteraction.class] &&
        [[(UITextInteraction*)interaction gesturesForFailureRequirements] containsObject:recognizer])
      return YES;
  return NO;
}

static BOOL isSliderTouch(UITouch* touch) {
  for (UIView* view = touch.view; view; view = view.superview)
    if ([view isKindOfClass:UISlider.class]) return YES;
  return NO;
}

static int kGestureScrollHoldContext;

@interface PeachScrollHold : NSObject
@property(nonatomic, weak) UITouch* touch;
- (instancetype)initWithScroll:(UIScrollView*)scroll;
- (void)applyHoldX:(BOOL)holdX x:(CGFloat)x holdY:(BOOL)holdY y:(CGFloat)y;
- (void)releaseHold;
- (void)finishOnTouchEnd;
@end

@implementation PeachScrollHold {
  UIScrollView* _scroll;
  BOOL _observing;
  BOOL _holdX, _holdY;
  CGFloat _x, _y;
  BOOL _clamping;
}
- (instancetype)initWithScroll:(UIScrollView*)scroll {
  if ((self = [super init])) _scroll = scroll;
  return self;
}
- (void)pin {
  if (_clamping || !_scroll || (!_holdX && !_holdY)) return;
  const UIEdgeInsets inset = _scroll.adjustedContentInset;
  CGPoint target = _scroll.contentOffset;
  if (_holdX) target.x = _x - inset.left;
  if (_holdY) target.y = _y - inset.top;
  if (!CGPointEqualToPoint(target, _scroll.contentOffset)) {
    _clamping = YES;
    _scroll.contentOffset = target;
    _clamping = NO;
  }
}
- (void)applyHoldX:(BOOL)holdX x:(CGFloat)x holdY:(BOOL)holdY y:(CGFloat)y {
  if (!_scroll) return;
  _holdX = holdX; _x = x;
  _holdY = holdY; _y = y;
  if (!_observing) {
    _observing = YES;
    [_scroll addObserver:self forKeyPath:@"contentOffset" options:0 context:&kGestureScrollHoldContext];
  }
  if ([_scroll isKindOfClass:PeachScrollView.class]) {
    [static_cast<PeachScrollView*>(_scroll) setGestureHoldX:_holdX x:_x holdY:_holdY y:_y];
  }
  [self pin];
}
- (void)observeValueForKeyPath:(NSString*)keyPath ofObject:(id)object
                        change:(NSDictionary<NSKeyValueChangeKey, id>*)change context:(void*)context {
  if (context != &kGestureScrollHoldContext) {
    [super observeValueForKeyPath:keyPath ofObject:object change:change context:context];
    return;
  }
  if (object == _scroll) [self pin];
}
- (void)releaseHold {
  if (!_scroll) return;
  if (_observing) {
    _observing = NO;
    [_scroll removeObserver:self forKeyPath:@"contentOffset" context:&kGestureScrollHoldContext];
  }
  if ([_scroll isKindOfClass:PeachScrollView.class]) {
    [static_cast<PeachScrollView*>(_scroll) clearGestureHold];
  }
  _holdX = _holdY = NO;
  _scroll = nil;
}
- (void)finishOnTouchEnd {
  if (!_scroll) return;
  [self pin];
  // keep the pin alive through this touch-end pass so UIKit's scroll pan cannot
  // start decelerating with the gesture's release velocity, then stop any bounce.
  dispatch_async(dispatch_get_main_queue(), ^{
    UIScrollView* scroll = self->_scroll;
    if (scroll) {
      const UIEdgeInsets inset = scroll.adjustedContentInset;
      CGPoint target = scroll.contentOffset;
      if (self->_holdX) target.x = self->_x - inset.left;
      if (self->_holdY) target.y = self->_y - inset.top;
      if (scroll.isDecelerating || !CGPointEqualToPoint(target, scroll.contentOffset)) {
        self->_clamping = YES;
        [scroll setContentOffset:target animated:NO];
        self->_clamping = NO;
      }
    }
    [self releaseHold];
  });
}
- (void)dealloc { [self releaseHold]; }
@end

struct NativeScrollStart {
  __weak UIScrollView* view;
  CGPoint offset;

  bool consumes(CGPoint drag) const {
    UIScrollView* scroll = view;
    if (!scroll.scrollEnabled || CGPointEqualToPoint(drag, CGPointZero)) return false;
    const bool horizontal = std::abs(drag.x) > std::abs(drag.y);
    const UIEdgeInsets inset = scroll.adjustedContentInset;
    const CGSize content = scroll.contentSize, viewport = scroll.bounds.size;
    const CGFloat min = horizontal ? -inset.left : -inset.top;
    const CGFloat max = horizontal ? content.width - viewport.width + inset.right
                                   : content.height - viewport.height + inset.bottom;
    const CGFloat start = horizontal ? offset.x : offset.y;
    return max > min && ((horizontal ? drag.x : drag.y) > 0 ? start > min : start < max);
  }
};

@interface PeachNativeDrag : NSObject {
@public
  CGPoint start;
  NSTimeInterval began;
  // began on a field; uikit clears the touch's view when the field's own gesture takes it
  BOOL onField;
  std::vector<NativeScrollStart> scrolls;
}
@property(nonatomic, weak) UIView* textInput;
- (CGPoint)translationForTouch:(UITouch*)touch;
@end

@implementation PeachNativeDrag
- (CGPoint)translationForTouch:(UITouch*)touch {
  const CGPoint point = [touch locationInView:nil];
  return CGPointMake(point.x - start.x, point.y - start.y);
}
@end

struct GestureKeys {
  JSStringRef type = JSStringCreateWithUTF8CString("type");
  JSStringRef surface = JSStringCreateWithUTF8CString("surface");
  JSStringRef timeMs = JSStringCreateWithUTF8CString("timeMs");
  JSStringRef state = JSStringCreateWithUTF8CString("state");
  JSStringRef oldState = JSStringCreateWithUTF8CString("oldState");
  JSStringRef pointers = JSStringCreateWithUTF8CString("pointers");
  JSStringRef pointerInside = JSStringCreateWithUTF8CString("pointerInside");
  JSStringRef source = JSStringCreateWithUTF8CString("source");
  JSStringRef sourceTouch = JSStringCreateWithUTF8CString("touch");
  JSStringRef sourcePointer = JSStringCreateWithUTF8CString("pointer");
  JSStringRef sourceWheel = JSStringCreateWithUTF8CString("wheel");
  JSStringRef entity = JSStringCreateWithUTF8CString("entity");
  JSStringRef x = JSStringCreateWithUTF8CString("x");
  JSStringRef y = JSStringCreateWithUTF8CString("y");
  JSStringRef surfaceX = JSStringCreateWithUTF8CString("surfaceX");
  JSStringRef surfaceY = JSStringCreateWithUTF8CString("surfaceY");
  JSStringRef translationX = JSStringCreateWithUTF8CString("translationX");
  JSStringRef translationY = JSStringCreateWithUTF8CString("translationY");
  JSStringRef velocityX = JSStringCreateWithUTF8CString("velocityX");
  JSStringRef velocityY = JSStringCreateWithUTF8CString("velocityY");
  JSStringRef durationMs = JSStringCreateWithUTF8CString("durationMs");
  JSStringRef scale = JSStringCreateWithUTF8CString("scale");
  JSStringRef rotation = JSStringCreateWithUTF8CString("rotation");
  JSStringRef focalX = JSStringCreateWithUTF8CString("focalX");
  JSStringRef focalY = JSStringCreateWithUTF8CString("focalY");
  JSStringRef pointer = JSStringCreateWithUTF8CString("pointer");
  JSStringRef stationary = JSStringCreateWithUTF8CString("stationary");
  JSStringRef width = JSStringCreateWithUTF8CString("width");
  JSStringRef height = JSStringCreateWithUTF8CString("height");
};

static const GestureKeys& gestureKeys() {
  static const GestureKeys keys;
  return keys;
}

static JSValueRef handleString(JSContextRef context, uint64_t handle) {
  char buf[24];
  std::snprintf(buf, sizeof(buf), "%llu", static_cast<unsigned long long>(handle));
  JSStringRef str = JSStringCreateWithUTF8CString(buf);
  JSValueRef value = JSValueMakeString(context, str);
  JSStringRelease(str);
  return value;
}

static inline void setNum(JSContextRef ctx, JSObjectRef obj, JSStringRef key, double val) {
  JSObjectSetProperty(ctx, obj, key, JSValueMakeNumber(ctx, val), kJSPropertyAttributeNone, nullptr);
}

static inline void setBool(JSContextRef ctx, JSObjectRef obj, JSStringRef key, bool val) {
  JSObjectSetProperty(ctx, obj, key, JSValueMakeBoolean(ctx, val), kJSPropertyAttributeNone, nullptr);
}

@class PeachGesturePeer;
@class PeachGestureInput;
@interface PeachGestures () <UIGestureRecognizerDelegate>
@property(nonatomic, weak) PeachJSC* runtime;
@property(nonatomic) JSGlobalContextRef context;
- (void)input:(UIEvent*)event inWindow:(UIWindow*)window;
- (void)dispatchPointers:(peach_pointer_phase)phase changed:(NSSet<UITouch*>*)changed time:(NSTimeInterval)time;
- (void)viewTouches:(NSSet<UITouch*>*)touches phase:(peach_touch_phase)phase root:(UIView<PeachInputRoot>*)view time:(NSTimeInterval)time;
- (void)cancelTouchesInView:(UIView*)view;
- (void)noteInputTracking:(PeachGestureInput*)input;
- (void)noteInputEnded:(PeachGestureInput*)input;
- (BOOL)ownsPan:(uint8_t)direction inView:(UIView*)view competingWith:(UIGestureRecognizer*)recognizer;
- (void)platformState:(peach_gesture_state)state recognizer:(peach_recognizer)recognizer;
- (PeachNativeDrag*)nativeDragForTouch:(UITouch*)touch;
- (BOOL)view:(UIView*)view belongsToPeer:(PeachGesturePeer*)peer;
@end

static BOOL allTouchesFinished(UIGestureRecognizer* recognizer, UIEvent* event) {
  NSSet<UITouch*>* tracked = [event touchesForGestureRecognizer:recognizer];
  NSSet<UITouch*>* touches = tracked.count ? tracked : event.allTouches;
  for (UITouch* touch in touches) {
    if (touch.phase != UITouchPhaseEnded && touch.phase != UITouchPhaseCancelled) return NO;
  }
  return YES;
}

@interface PeachGesturePeer : UIGestureRecognizer <UIGestureRecognizerDelegate>
@property(nonatomic, weak) PeachGestures* owner;
@property(nonatomic) peach_recognizer handle;
@property(nonatomic) peach_node node;
@property(nonatomic) peach_recognizer_kind kind;
@property(nonatomic) BOOL applying;
@property(nonatomic) uint8_t touchPolicy;
@property(nonatomic) BOOL manualPan;
@property(nonatomic) BOOL simultaneousWithScroll;
@property(nonatomic, weak, readonly) UITouch* activeTouch;
- (void)applyTouchDelivery;
- (BOOL)allowsActivationForTouch:(UITouch*)touch;
- (void)cancelCompetingDescendantScrolls;
@end
@implementation PeachGesturePeer {
  __weak UIView* _protectedTextInput;
  BOOL _protectsText;
  __weak UITouch* _panTouch;
  PeachNativeDrag* _nativeDrag;
}
- (UITouch*)activeTouch { return _panTouch; }
- (void)cancelCompetingDescendantScrolls {
  if (!_nativeDrag || self.simultaneousWithScroll) return;
  for (const auto& start : _nativeDrag->scrolls) {
    UIScrollView* scroll = start.view;
    if (!scroll || ![self.owner view:scroll belongsToPeer:self]) continue;
    UIGestureRecognizer* pan = scroll.panGestureRecognizer;
    if ([self gestureRecognizer:self shouldRecognizeSimultaneouslyWithGestureRecognizer:pan]) continue;
    if (pan.enabled && (pan.state == UIGestureRecognizerStateBegan || pan.state == UIGestureRecognizerStateChanged)) {
      pan.enabled = NO;
      pan.enabled = YES;
    }
  }
}
- (void)applyTouchDelivery {
  self.cancelsTouchesInView = !_protectsText && (_touchPolicy & 2);
  const bool nativeTouch = _protectsText || (_nativeDrag && !_nativeDrag->scrolls.empty());
  self.delaysTouchesBegan = !nativeTouch && (_touchPolicy & 4);
  self.delaysTouchesEnded = !nativeTouch && (_touchPolicy & 8);
}
- (BOOL)gestureRecognizer:(UIGestureRecognizer*)recognizer shouldReceiveTouch:(UITouch*)touch {
  if (self.kind == PEACH_RECOGNIZER_PAN && isSliderTouch(touch)) return NO;
  if (!_protectsText) {
    if (UIView* input = textInputForTouch(touch)) {
      _protectedTextInput = input;
      _protectsText = YES;
    }
  }
  if (!_panTouch && (self.kind == PEACH_RECOGNIZER_PAN || self.kind == PEACH_RECOGNIZER_MANUAL)) {
    _panTouch = touch;
    _nativeDrag = [self.owner nativeDragForTouch:touch];
  }
  if (_protectsText || _nativeDrag) [self applyTouchDelivery];
  return YES;
}
- (void)reset {
  [super reset];
  const bool restoresDelivery = _protectsText || _nativeDrag;
  _protectsText = NO;
  _protectedTextInput = nil;
  _panTouch = nil;
  _nativeDrag = nil;
  if (restoresDelivery) [self applyTouchDelivery];
}
- (BOOL)scrollMayPrevent:(UIGestureRecognizer*)other {
  UITouch* touch = _panTouch;
  if (!touch || !_nativeDrag || self.state == UIGestureRecognizerStateFailed) return YES;
  if ([self gestureRecognizer:self shouldRecognizeSimultaneouslyWithGestureRecognizer:other]) return NO;
  for (const auto& start : _nativeDrag->scrolls) {
    UIScrollView* scroll = start.view;
    if (other != scroll.panGestureRecognizer || ![self.owner view:scroll belongsToPeer:self]) continue;
    return self.state == UIGestureRecognizerStatePossible && start.consumes([_nativeDrag translationForTouch:touch]);
  }
  return YES;
}
- (BOOL)allowsActivationForTouch:(UITouch*)touch {
  if (isSliderTouch(touch)) return NO;
  PeachNativeDrag* contact = [self.owner nativeDragForTouch:touch];
  if (!contact) return YES;
  const CGPoint drag = [contact translationForTouch:touch];
  for (const auto& start : contact->scrolls) {
    UIScrollView* scroll = start.view;
    UIGestureRecognizer* pan = scroll.panGestureRecognizer;
    if (scroll != self.view && [self.view isDescendantOfView:scroll]) continue;
    if (pan.enabled && start.consumes(drag) &&
        ![self gestureRecognizer:self shouldRecognizeSimultaneouslyWithGestureRecognizer:pan]) return NO;
  }
  UIView* input = contact.textInput;
  UIGestureRecognizer* textScroll = [input isKindOfClass:UIScrollView.class]
    ? static_cast<UIScrollView*>(input).panGestureRecognizer : nil;
  for (UIGestureRecognizer* other in touch.gestureRecognizers) {
    if (other != textScroll && other.cancelsTouchesInView && ![other isKindOfClass:PeachGesturePeer.class] &&
        isTextGesture(other, input) &&
        (other.state == UIGestureRecognizerStateBegan || other.state == UIGestureRecognizerStateChanged))
      return NO;
  }
  return YES;
}
- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event { [self.owner input:event inWindow:self.view.window]; }
- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event { [self.owner input:event inWindow:self.view.window]; }
- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [self.owner input:event inWindow:self.view.window];
  // release UIKit's gesture environment when all touches lift while still possible.
  if (allTouchesFinished(self, event) && self.state == UIGestureRecognizerStatePossible) {
    self.applying = YES;
    self.state = UIGestureRecognizerStateFailed;
    self.applying = NO;
  }
}
- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [self.owner input:event inWindow:self.view.window];
  if (!allTouchesFinished(self, event)) return;
  if (self.state == UIGestureRecognizerStateBegan || self.state == UIGestureRecognizerStateChanged) {
    self.applying = YES;
    self.state = UIGestureRecognizerStateCancelled;
    self.applying = NO;
  } else if (self.state == UIGestureRecognizerStatePossible) {
    self.applying = YES;
    self.state = UIGestureRecognizerStateFailed;
    self.applying = NO;
  }
}
- (BOOL)canPreventGestureRecognizer:(UIGestureRecognizer*)other {
  if ([self gestureRecognizer:self shouldRecognizeSimultaneouslyWithGestureRecognizer:other]) return NO;
  if (![self scrollMayPrevent:other]) return YES;
  if ([other isKindOfClass:PeachGesturePeer.class] || isTextGesture(other, _protectedTextInput)) return NO;
  if ([other.view isKindOfClass:PeachScrollView.class]) {
    PeachScrollView* scroll = static_cast<PeachScrollView*>(other.view);
    if (scroll.cssScroll && other == scroll.panGestureRecognizer) return NO;
  }
  return YES;
}
- (BOOL)canBePreventedByGestureRecognizer:(UIGestureRecognizer*)other {
  if ([self gestureRecognizer:self shouldRecognizeSimultaneouslyWithGestureRecognizer:other]) return NO;
  return ![other isKindOfClass:PeachGesturePeer.class] && [self scrollMayPrevent:other];
}
- (BOOL)gestureRecognizer:(UIGestureRecognizer*)recognizer
    shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer*)other {
  if (isTextGesture(other, _protectedTextInput)) return NO;
  if (![other.view isKindOfClass:UIScrollView.class]) return NO;
  UIScrollView* scroll = (UIScrollView*)other.view;
  if (other != scroll.panGestureRecognizer) return NO;
  if (self.simultaneousWithScroll && [self.owner view:scroll belongsToPeer:self])
    return YES;
  PeachGestures* owner = self.owner;
  for (UIGestureRecognizer* recognizer in scroll.gestureRecognizers) {
    if (![recognizer isKindOfClass:PeachGesturePeer.class]) continue;
    PeachGesturePeer* native = (PeachGesturePeer*)recognizer;
    if (native.kind != PEACH_RECOGNIZER_NATIVE_VIEW || !native.enabled || native.owner != owner) continue;
    if (native == self || peach_core_recognizers_simultaneous(owner.runtime.core, self.handle, native.handle))
      return YES;
  }
  return NO;
}
- (void)setState:(UIGestureRecognizerState)state {
  [super setState:state];
  if (!self.applying && (state == UIGestureRecognizerStateCancelled || state == UIGestureRecognizerStateFailed)) {
    // defer external gesture cancellation out of UIKit/Gestures.framework's UpdateCycle so
    // core callbacks cannot re-entrantly mutate sibling recognizer states or remove recognizers.
    __weak PeachGesturePeer* weakSelf = self;
    __weak PeachGestures* owner = self.owner;
    const peach_recognizer handle = self.handle;
    const peach_gesture_state mapped = state == UIGestureRecognizerStateFailed
      ? PEACH_GESTURE_FAILED : PEACH_GESTURE_CANCELLED;
    const uint64_t stateSequence = eventSequence;
    dispatch_async(dispatch_get_main_queue(), ^{
      PeachGesturePeer* peer = weakSelf;
      PeachGestures* strongOwner = owner;
      if (!peer || !strongOwner || peer.owner != strongOwner || !strongOwner.runtime.core) return;
      if (eventSequence != stateSequence) return;
      if (peer.state == UIGestureRecognizerStateBegan || peer.state == UIGestureRecognizerStateChanged) return;
      [strongOwner platformState:mapped recognizer:handle];
    });
  }
}
@end

// a long press on range-selectable text, one per input root, which takes the touches whose
// innermost root it is: it begins the scope's selection and cancels the core's pointers
@interface PeachTextRangePress : PeachTextSelectionPress <UIGestureRecognizerDelegate>
@property(nonatomic, weak) PeachGestures* owner;
@property(nonatomic) peach_node paragraph;
@end

@interface PeachGestureInput : UIGestureRecognizer
@property(nonatomic, weak) PeachGestures* owner;
- (void)cancelTracking;
@end
@implementation PeachGestureInput {
  BOOL _ending;
}
- (instancetype)init { self = [super init]; if (self) { self.cancelsTouchesInView = NO; self.delaysTouchesEnded = NO; } return self; }
- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  _ending = NO;
  [self.owner noteInputTracking:self];
  [self.owner input:event inWindow:self.view.window];
}
- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event { [self.owner input:event inWindow:self.view.window]; }
- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [self.owner input:event inWindow:self.view.window];
  // leaving a gesture recognizer in Possible with tracked touches stalls UIKit's
  // gesture environment reset after menus, swipes, or system interruptions.
  if (allTouchesFinished(self, event) && self.state == UIGestureRecognizerStatePossible) {
    _ending = YES;
    self.state = UIGestureRecognizerStateFailed;
  }
}
- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  [self.owner input:event inWindow:self.view.window];
  if (allTouchesFinished(self, event) && self.state == UIGestureRecognizerStatePossible)
    self.state = UIGestureRecognizerStateFailed;
}
- (BOOL)canPreventGestureRecognizer:(UIGestureRecognizer*)other { return NO; }
// react native RCTSurfaceTouchHandler: a recognizer outside the surface, such as a native scroll view hosting
// it, takes the touch, and the reset cancels what the surface still tracks
- (BOOL)canBePreventedByGestureRecognizer:(UIGestureRecognizer*)other { return ![other.view isDescendantOfView:self.view]; }
- (void)cancelTracking {
  if (self.state != UIGestureRecognizerStatePossible || self.numberOfTouches == 0) return;
  _ending = YES;
  self.state = UIGestureRecognizerStateFailed;
}
- (void)reset {
  const BOOL endedNormally = _ending;
  _ending = NO;
  [self.owner noteInputEnded:self];
  [super reset];
  if (!endedNormally) {
    // defer touch/peer cancellation out of UIKit/Gestures.framework's UpdateCycle reset pass,
    // and skip if a newer touch event sequence has already started.
    __weak PeachGestures* owner = self.owner;
    __weak UIView* view = self.view;
    const uint64_t resetSequence = eventSequence;
    dispatch_async(dispatch_get_main_queue(), ^{
      PeachGestures* strongOwner = owner;
      UIView* strongView = view;
      if (!strongOwner || !strongView || eventSequence != resetSequence) return;
      [strongOwner cancelTouchesInView:strongView];
    });
  }
}
@end

@interface PeachGestureSwitch : UISwitch
@property(nonatomic, weak) PeachGestures* owner;
@property(nonatomic) peach_node node;
@end
@implementation PeachGestureSwitch
- (instancetype)init {
  self = [super init];
  if (self) [self addTarget:self action:@selector(changed) forControlEvents:UIControlEventValueChanged];
  return self;
}
- (void)changed {
  JSGlobalContextRef ctx = self.owner.context;
  if (!ctx) return;
  peach::JscApiLock lock(ctx);
  const JSValueRef args[2] = {handleString(ctx, self.node), JSValueMakeBoolean(ctx, self.on)};
  [self.owner.runtime invoke:"peachSwitchChange" count:2 args:args];
}
@end

@implementation PeachTextRangePress
- (BOOL)selectsRange { return YES; }
- (BOOL)gestureRecognizer:(UIGestureRecognizer*)recognizer shouldReceiveTouch:(UITouch*)touch {
  if (self.numberOfTouches || PeachInputRootOf(touch.view) != self.view) return NO;
  const CGPoint point = [touch locationInView:self.view];
  if ([PeachContextMenu opensFrom:touch.view in:self.view at:point]) return NO;
  self.paragraph = PeachRangeTextAtPoint(touch.view, self.view, point);
  return self.paragraph != 0;
}
- (BOOL)gestureRecognizer:(UIGestureRecognizer*)recognizer
    shouldBeRequiredToFailByGestureRecognizer:(UIGestureRecognizer*)other {
  return [other isKindOfClass:UILongPressGestureRecognizer.class] && other != self;
}
// as UITextView's in a scroll view: a pan that moves first takes the touch, and once the press
// selects, the scroll or sheet pan that has not begun fails, so a drag extends the selection
- (BOOL)gestureRecognizer:(UIGestureRecognizer*)recognizer
    shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer*)other {
  return ![other isKindOfClass:UIPanGestureRecognizer.class];
}
@end

struct PeachGestureRecord {
  peach_recognizer_info info;
  uint64_t seen;
};

static bool PeachSameRecognizer(const peach_recognizer_info& a, const peach_recognizer_info& b) {
  return a.node == b.node && a.kind == b.kind && a.flags == b.flags &&
      a.cancels_touches_in_view == b.cancels_touches_in_view &&
      a.delays_touches_began == b.delays_touches_began && a.delays_touches_ended == b.delays_touches_ended;
}

@implementation PeachGestures {
 @public
  std::unordered_map<peach_recognizer, PeachGesturePeer*> _peers;
  NSMutableDictionary<NSNumber*, PeachGestureSwitch*>* _switches;
  NSMapTable<UIView*, PeachGestureInput*>* _inputs;
  NSMutableSet<PeachGestureInput*>* _trackingInputs;
  NSMapTable<UITouch*, UIView<PeachInputRoot>*>* _roots;
  // the touched view's parent at touch down; uikit delivers no responder callback to a view moved since
  NSMapTable<UITouch*, UIView*>* _parents;
  NSMapTable<UITouch*, NSArray<UIGestureRecognizer*>*>* _textTouches;
  NSMapTable<UITouch*, PeachNativeDrag*>* _nativeDrags;
  NSHashTable<UIGestureRecognizer*>* _textGestures;
  NSMutableSet<UITouch*>* _activeTouches;
  NSPointerArray* _touches;
  uint64_t _eventSequence;
  peach_core* _recognizerCore;
  peach_surface _recognizerSurface;
  uint64_t _recognizerRevision, _recognizerStamp;
  std::vector<peach_recognizer_info> _recognizerRead;
  std::unordered_map<peach_recognizer, PeachGestureRecord> _records;
  std::unordered_map<peach_node, std::vector<peach_recognizer>> _nodeRecords;
  // records added or changed since peers last synced
  std::vector<peach_recognizer> _unsyncedRecords;
  std::vector<peach_node> _nodeChanges;
  uint64_t _nodesRevision, _nodeChangesBase;
  __weak UIEvent* _externalEvent;
  NSTimeInterval _externalEventTime;
  NSMapTable<UIView*, PeachTextRangePress*>* _rangePresses;
  NSMapTable<UIView*, UIPanGestureRecognizer*>* _indirectScrolls;
  NSMapTable<UIView*, UIPinchGestureRecognizer*>* _indirectPinches;
  PeachTextSelection* _textSelection;
  uint32_t _nextScrollId;
  NSMapTable<NSNumber*, UIScrollView*>* _scrollHandles;
  NSMapTable<NSNumber*, UITouch*>* _scrollTouches;
  NSMutableDictionary<NSNumber*, PeachScrollHold*>* _scrollHolds;
}
- (instancetype)init {
  self = [super init];
  if (self) {
    _switches = [NSMutableDictionary dictionary];
    _inputs = [NSMapTable weakToStrongObjectsMapTable];
    _trackingInputs = [NSMutableSet set];
    _rangePresses = [NSMapTable weakToStrongObjectsMapTable];
    _indirectScrolls = [NSMapTable weakToStrongObjectsMapTable];
    _indirectPinches = [NSMapTable weakToStrongObjectsMapTable];
    _roots = [NSMapTable weakToStrongObjectsMapTable];
    _parents = [NSMapTable weakToWeakObjectsMapTable];
    _textTouches = [NSMapTable weakToStrongObjectsMapTable];
    _nativeDrags = [NSMapTable weakToStrongObjectsMapTable];
    _textGestures = [NSHashTable weakObjectsHashTable];
    _activeTouches = [NSMutableSet set];
    _touches = [NSPointerArray weakObjectsPointerArray];
    _scrollHandles = [NSMapTable strongToWeakObjectsMapTable];
    _scrollTouches = [NSMapTable strongToWeakObjectsMapTable];
    _scrollHolds = [NSMutableDictionary dictionary];
    _eventSequence = UINT64_MAX;
    _nodesRevision = 1;
    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    [center addObserver:self selector:@selector(cancelAllTouches) name:UIApplicationWillResignActiveNotification object:nil];
    [center addObserver:self selector:@selector(cancelAllTouches) name:UIApplicationDidEnterBackgroundNotification object:nil];
    [center addObserver:self selector:@selector(sceneWillDeactivate:) name:UISceneWillDeactivateNotification object:nil];
    if (!activeGestures) activeGestures = [NSHashTable weakObjectsHashTable];
    [activeGestures addObject:self];
  }
  return self;
}
- (void)dealloc {
  [NSNotificationCenter.defaultCenter removeObserver:self];
}
- (void)platformState:(peach_gesture_state)state recognizer:(peach_recognizer)recognizer {
  peach_core_cancel_recognizer_touches(self.runtime.core, recognizer);
  peach_core_set_recognizer_state(self.runtime.core, recognizer, state, -1);
}
- (void)rangePressed:(PeachTextRangePress*)press {
  if (!_textSelection) _textSelection = [[PeachTextSelection alloc] initWithRuntime:self.runtime];
  [_textSelection press:press paragraph:press.paragraph];
}
- (BOOL)gestureRecognizer:(UIGestureRecognizer*)recognizer
    shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer*)other {
  if ([recognizer isKindOfClass:UIPanGestureRecognizer.class] &&
      [other.view isKindOfClass:UIScrollView.class] &&
      other == static_cast<UIScrollView*>(other.view).panGestureRecognizer) {
    return NO;
  }
  return YES;
}
- (void)indirectScroll:(UIPanGestureRecognizer*)pan {
  if (pan.state != UIGestureRecognizerStateChanged) return;
  UIView<PeachInputRoot>* root = PeachInputRootOf(pan.view);
  peach_core* core = self.runtime.core;
  if (!root || !core) return;
  UIView* coord = root.inputCoordinateView;
  const CGPoint delta = [pan translationInView:coord];
  if (delta.x == 0 && delta.y == 0) return;
  [pan setTranslation:CGPointZero inView:coord];
  const CGPoint point = [pan locationInView:coord], origin = coreTouchOrigin(root, core);
  uint32_t held = 0;
  peach_input_wheel(core, self.runtime.surface, point.x + origin.x, point.y + origin.y,
                    -delta.x, -delta.y, NSProcessInfo.processInfo.systemUptime * 1000.0, &held);
}
- (void)indirectPinch:(UIPinchGestureRecognizer*)pinch {
  UIView<PeachInputRoot>* root = PeachInputRootOf(pinch.view);
  peach_core* core = self.runtime.core;
  if (!root || !core) return;
  uint32_t phase = 1u;
  if (pinch.state == UIGestureRecognizerStateBegan) phase = 0u;
  else if (pinch.state == UIGestureRecognizerStateEnded ||
           pinch.state == UIGestureRecognizerStateCancelled ||
           pinch.state == UIGestureRecognizerStateFailed) phase = 2u;
  else if (pinch.state != UIGestureRecognizerStateChanged) return;
  UIView* coord = root.inputCoordinateView;
  const CGPoint point = [pinch locationInView:coord], origin = coreTouchOrigin(root, core);
  uint32_t held = PEACH_WHEEL_MAGNIFY_FLAG | phase;
  peach_input_wheel(core, self.runtime.surface, point.x + origin.x, point.y + origin.y,
                    pinch.scale, 0.0, NSProcessInfo.processInfo.systemUptime * 1000.0, &held);
}
- (void)attachInput:(UIView*)root {
  if (!root || [_inputs objectForKey:root]) return;
  PeachGestureInput* input = [PeachGestureInput new]; input.owner = self;
  [root addGestureRecognizer:input]; [_inputs setObject:input forKey:root];
  PeachTextRangePress* press = [[PeachTextRangePress alloc] initWithTarget:self action:@selector(rangePressed:)];
  press.owner = self;
  press.delegate = press;
  [root addGestureRecognizer:press];
  [_rangePresses setObject:press forKey:root];
  UIPanGestureRecognizer* indirectScroll = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(indirectScroll:)];
  indirectScroll.allowedScrollTypesMask = UIScrollTypeMaskAll;
  indirectScroll.maximumNumberOfTouches = 0;
  indirectScroll.cancelsTouchesInView = NO;
  indirectScroll.delaysTouchesBegan = NO;
  indirectScroll.delaysTouchesEnded = NO;
  indirectScroll.delegate = self;
  [root addGestureRecognizer:indirectScroll];
  [_indirectScrolls setObject:indirectScroll forKey:root];
  UIPinchGestureRecognizer* indirectPinch = [[UIPinchGestureRecognizer alloc] initWithTarget:self action:@selector(indirectPinch:)];
  indirectPinch.allowedTouchTypes = @[@(UITouchTypeIndirectPointer)];
  indirectPinch.cancelsTouchesInView = NO;
  indirectPinch.delaysTouchesBegan = NO;
  indirectPinch.delaysTouchesEnded = NO;
  indirectPinch.delegate = self;
  [root addGestureRecognizer:indirectPinch];
  [_indirectPinches setObject:indirectPinch forKey:root];
}
- (void)gestureNode:(peach_node)node {
  _nodeChanges.push_back(node);
  ++_nodesRevision;
}
- (void)linkRecord:(peach_recognizer)handle node:(peach_node)node {
  auto& owned = _nodeRecords[node];
  owned.push_back(handle);
  if (owned.size() == 1) [self gestureNode:node];
}
- (void)unlinkRecord:(peach_recognizer)handle node:(peach_node)node {
  const auto found = _nodeRecords.find(node);
  if (found == _nodeRecords.end()) return;
  std::erase(found->second, handle);
  if (!found->second.empty()) return;
  _nodeRecords.erase(found);
  [self gestureNode:node];
}
- (void)dropPeer:(peach_recognizer)handle {
  const auto found = _peers.find(handle);
  if (found == _peers.end()) return;
  PeachGesturePeer* peer = found->second;
  peer.owner = nil;
  [peer.view removeGestureRecognizer:peer];
  _peers.erase(found);
}
- (void)refreshRecognizers {
  PeachJSC* runtime = self.runtime;
  peach_core* core = runtime.core;
  const peach_surface surface = runtime.surface;
  const uint64_t revision = peach_core_recognizer_revision(core);
  const bool rebased = core != _recognizerCore || surface != _recognizerSurface;
  if (!rebased && revision == _recognizerRevision) return;
  _recognizerCore = core;
  _recognizerSurface = surface;
  _recognizerRevision = revision;
  const peach_core_impl::SurfaceScope scope(core, surface);
  _recognizerRead.resize(scope ? peach_core_recognizers(core, nullptr, 0) : 0);
  if (!_recognizerRead.empty())
    peach_core_recognizers(core, _recognizerRead.data(), _recognizerRead.size());
  const uint64_t stamp = ++_recognizerStamp;
  for (const auto& info : _recognizerRead) {
    const auto [found, added] = _records.try_emplace(info.recognizer);
    auto& record = found->second;
    record.seen = stamp;
    if (!added && !rebased && PeachSameRecognizer(record.info, info)) continue;
    if (added || record.info.node != info.node) {
      if (!added) [self unlinkRecord:info.recognizer node:record.info.node];
      [self linkRecord:info.recognizer node:info.node];
    }
    record.info = info;
    _unsyncedRecords.push_back(info.recognizer);
  }
  for (auto it = _records.begin(); it != _records.end();) {
    if (it->second.seen == stamp) {
      ++it;
      continue;
    }
    [self dropPeer:it->first];
    [self unlinkRecord:it->first node:it->second.info.node];
    it = _records.erase(it);
  }
}
- (BOOL)changedSinceGestureNodes:(uint64_t)revision {
  [self refreshRecognizers];
  return revision != _nodesRevision || !_unsyncedRecords.empty();
}
- (uint64_t)gestureNodesSince:(uint64_t)revision visit:(void (^)(peach_node node, BOOL member))visit {
  [self refreshRecognizers];
  if (revision == _nodesRevision) return revision;
  const auto member = [&](peach_node node) {
    return _nodeRecords.contains(node) || _switches[@(node)] != nil;
  };
  if (revision == _nodeChangesBase) {
    for (const peach_node node : _nodeChanges) visit(node, member(node));
  } else {
    for (const auto& [node, _] : _nodeRecords) visit(node, YES);
    for (NSNumber* node in _switches) visit(node.unsignedLongLongValue, YES);
  }
  _nodeChanges.clear();
  _nodeChangesBase = _nodesRevision;
  return _nodesRevision;
}
- (void)syncRecord:(const peach_recognizer_info&)record inMount:(PeachMount*)mount {
  // hover follows a pointer with nothing pressed, so it takes no touches. a touch peer for it would
  // stay possible through every touch and hold the touches it delays from the views beneath it
  if (record.kind == PEACH_RECOGNIZER_HOVER) return [self dropPeer:record.recognizer];
  UIView* view = PeachDrawnRowGestureView([mount viewForNode:record.node]);
  if (!view) return;
  PeachGesturePeer* peer = nil;
  if (const auto found = _peers.find(record.recognizer); found != _peers.end()) {
    peer = found->second;
    if (peer.node != record.node) peer.node = record.node;
  } else {
    peer = [PeachGesturePeer new];
    peer.owner = self; peer.handle = record.recognizer; peer.node = record.node; peer.delegate = peer;
    _peers.emplace(record.recognizer, peer);
  }
  const BOOL enabled = !(record.flags & PEACH_RECOGNIZER_DISABLED);
  const BOOL cancels = record.cancels_touches_in_view != PEACH_TOGGLE_OFF;
  const BOOL delaysBegan = record.delays_touches_began == PEACH_TOGGLE_ON;
  const BOOL delaysEnded = record.delays_touches_ended != PEACH_TOGGLE_OFF;
  const uint8_t policy = enabled | (cancels << 1) | (delaysBegan << 2) | (delaysEnded << 3);
  const bool manualPan = record.kind == PEACH_RECOGNIZER_PAN && (record.flags & PEACH_RECOGNIZER_MANUAL_ACTIVATION);
  const BOOL simultaneousScroll = (record.flags & PEACH_RECOGNIZER_SIMULTANEOUS_WITH_SCROLL) != 0;
  const bool changed = peer.kind != record.kind || peer.touchPolicy != policy || peer.manualPan != manualPan ||
    peer.simultaneousWithScroll != simultaneousScroll;
  if (changed) peer.kind = record.kind;
  const bool rehosted = peer.view != view;
  if (rehosted) { [peer.view removeGestureRecognizer:peer]; [view addGestureRecognizer:peer]; }
  if (changed || rehosted) {
    peer.touchPolicy = policy;
    peer.manualPan = manualPan;
    peer.simultaneousWithScroll = simultaneousScroll;
    peer.enabled = enabled;
    [peer applyTouchDelivery];
  }
}
- (BOOL)synchronizePeersInMount:(PeachMount*)mount {
  [self refreshRecognizers];
  __block BOOL changed = !_unsyncedRecords.empty();
  std::vector<peach_recognizer> unsynced;
  unsynced.swap(_unsyncedRecords);
  for (const peach_recognizer handle : unsynced)
    if (const auto found = _records.find(handle); found != _records.end())
      [self syncRecord:found->second.info inMount:mount];
  [mount consumeDirtyGestureNodes:^(peach_node node) {
    changed = YES;
    const auto owned = self->_nodeRecords.find(node);
    if (owned == self->_nodeRecords.end()) return;
    for (const peach_recognizer handle : owned->second)
      [self syncRecord:self->_records.at(handle).info inMount:mount];
  }];
  return changed;
}
- (void)synchronizeAfterLayout:(BOOL)layoutChanged {
  PeachMount* mount = self.runtime.mount;
  [_textSelection mounted];
  const BOOL bindingsChanged = [self synchronizePeersInMount:mount];
  if ((!layoutChanged && !bindingsChanged) || !_switches.count) return;
  for (NSNumber* key in _switches.allKeys) {
    PeachGestureSwitch* control = _switches[key]; UIView* view = [mount viewForNode:key.unsignedLongLongValue];
    if (!view) continue;
    if (control.superview != view) {
      [view addSubview:control];
      control.autoresizingMask = UIViewAutoresizingFlexibleLeftMargin | UIViewAutoresizingFlexibleRightMargin |
        UIViewAutoresizingFlexibleTopMargin | UIViewAutoresizingFlexibleBottomMargin;
    }
    const CGPoint center = CGPointMake(CGRectGetMidX(view.bounds), CGRectGetMidY(view.bounds));
    if (!CGPointEqualToPoint(control.center, center)) control.center = center;
  }
}
- (BOOL)event:(peach_recognizer)handle value:(const peach_gesture_event*)event time:(double)time
    compatibility:(BOOL)compatibility {
  const auto found = _peers.find(handle);
  PeachGesturePeer* peer = found == _peers.end() ? nil : found->second;
  if (peer && peer.view && event->state != PEACH_GESTURE_BEGAN && event->state != PEACH_GESTURE_POSSIBLE) {
    const UIGestureRecognizerState current = peer.state;
    const BOOL terminal = current == UIGestureRecognizerStateEnded ||
      current == UIGestureRecognizerStateCancelled || current == UIGestureRecognizerStateFailed;
    if (event->state == PEACH_GESTURE_ACTIVE) {
      if (terminal) {
        [self platformState:PEACH_GESTURE_FAILED recognizer:handle];
        return NO;
      }
      const UIGestureRecognizerState next =
        (current == UIGestureRecognizerStateBegan || current == UIGestureRecognizerStateChanged)
          ? UIGestureRecognizerStateChanged : UIGestureRecognizerStateBegan;
      peer.applying = YES; peer.state = next; peer.applying = NO;
      if (peer.state != next) {
        [self platformState:PEACH_GESTURE_FAILED recognizer:handle];
        return NO;
      }
      if (next == UIGestureRecognizerStateBegan && peer.kind == PEACH_RECOGNIZER_PAN && !peer.simultaneousWithScroll) {
        [peer cancelCompetingDescendantScrolls];
      }
    } else if (!terminal) {
      UIGestureRecognizerState next = current;
      if (event->state == PEACH_GESTURE_ENDED) {
        // a manual end from began can finish tracking without winning the native touch.
        next = current == UIGestureRecognizerStatePossible && event->old_state == PEACH_GESTURE_BEGAN
          ? UIGestureRecognizerStateFailed : UIGestureRecognizerStateEnded;
      } else if (event->state == PEACH_GESTURE_FAILED) {
        next = (current == UIGestureRecognizerStateBegan || current == UIGestureRecognizerStateChanged)
          ? UIGestureRecognizerStateCancelled : UIGestureRecognizerStateFailed;
      } else if (current == UIGestureRecognizerStateBegan || current == UIGestureRecognizerStateChanged) {
        next = UIGestureRecognizerStateCancelled;
      } else if (current == UIGestureRecognizerStatePossible && peer.numberOfTouches > 0) {
        next = UIGestureRecognizerStateFailed;
      }
      if (next != current) {
        peer.applying = YES; peer.state = next; peer.applying = NO;
      }
    }
  }
  if (PeachDiagnosticsEnabled && peer && event->state != event->old_state) {
    if (peer.kind == PEACH_RECOGNIZER_TAP && event->state == PEACH_GESTURE_ENDED)
      PeachDiagnosticEvent(PeachDiagnosticKind::Input, 1);
    else if (peer.kind == PEACH_RECOGNIZER_PAN && event->state == PEACH_GESTURE_ACTIVE)
      PeachDiagnosticEvent(PeachDiagnosticKind::Input, 2);
    else if (peer.kind == PEACH_RECOGNIZER_PAN && event->state == PEACH_GESTURE_CANCELLED)
      PeachDiagnosticEvent(PeachDiagnosticKind::Input, 3);
  }
  if (!compatibility) return YES;
  JSGlobalContextRef ctx = self.context;
  if (!ctx) return YES;
  peach_world_hit hit;
  const bool picked = peach_world_pick(self.runtime.core, self.runtime.surface,
      event->surface_x, event->surface_y, &hit) == PEACH_OK;
  peach::JscApiLock lock(ctx);
  const auto& k = gestureKeys();
  JSObjectRef payload = JSObjectMake(ctx, nullptr, nullptr);
  JSValueProtect(ctx, payload);
  setNum(ctx, payload, k.type, PEACH_EVENT_GESTURE);
  setNum(ctx, payload, k.surface, self.runtime.surface);
  setNum(ctx, payload, k.timeMs, time);
  setNum(ctx, payload, k.state, event->state);
  setNum(ctx, payload, k.oldState, event->old_state);
  setNum(ctx, payload, k.pointers, event->pointers);
  setBool(ctx, payload, k.pointerInside, (event->pointer_inside & PEACH_GESTURE_POINTER_INSIDE) != 0);
  const uint32_t sourceCode = (event->pointer_inside >> PEACH_GESTURE_SOURCE_SHIFT) & 3u;
  JSStringRef sourceValue = sourceCode == PEACH_GESTURE_SOURCE_WHEEL ? k.sourceWheel
                          : sourceCode == PEACH_GESTURE_SOURCE_POINTER ? k.sourcePointer
                                                                       : k.sourceTouch;
  JSObjectSetProperty(ctx, payload, k.source, JSValueMakeString(ctx, sourceValue),
                      kJSPropertyAttributeNone, nullptr);
  JSObjectSetProperty(ctx, payload, k.entity,
      picked ? JSValueMakeNumber(ctx, hit.entity) : JSValueMakeNull(ctx), kJSPropertyAttributeNone, nullptr);
  setNum(ctx, payload, k.x, event->x);
  setNum(ctx, payload, k.y, event->y);
  setNum(ctx, payload, k.surfaceX, event->surface_x);
  setNum(ctx, payload, k.surfaceY, event->surface_y);
  setNum(ctx, payload, k.translationX, event->translation_x);
  setNum(ctx, payload, k.translationY, event->translation_y);
  setNum(ctx, payload, k.velocityX, event->velocity_x);
  setNum(ctx, payload, k.velocityY, event->velocity_y);
  setNum(ctx, payload, k.durationMs, std::isfinite(event->duration_ms) ? event->duration_ms : 0);
  setNum(ctx, payload, k.scale, event->scale);
  setNum(ctx, payload, k.rotation, event->rotation);
  setNum(ctx, payload, k.focalX, event->focal_x);
  setNum(ctx, payload, k.focalY, event->focal_y);
  const JSValueRef args[2] = {handleString(ctx, handle), payload};
  [self.runtime invoke:"peachGestureEvent" count:2 args:args];
  JSValueUnprotect(ctx, payload);
  return YES;
}
- (PeachNativeDrag*)nativeDragForTouch:(UITouch*)touch {
  if (!touch) return nil;
  PeachNativeDrag* contact = [_nativeDrags objectForKey:touch];
  if (contact) return contact;
  contact = [PeachNativeDrag new];
  contact->start = [touch locationInView:nil];
  contact->began = NSProcessInfo.processInfo.systemUptime;
  contact.textInput = textInputForTouch(touch);
  contact->onField = textInput(touch.view) != nil;
  for (UIView* view = touch.view; view; view = view.superview) {
    if (![view isKindOfClass:UIScrollView.class]) continue;
    UIScrollView* scroll = static_cast<UIScrollView*>(view);
    // reaching the edge during a scrolling gesture must not turn it into a different drag.
    if (scroll.scrollEnabled) contact->scrolls.push_back({scroll, scroll.contentOffset});
  }
  [_nativeDrags setObject:contact forKey:touch];
  return contact;
}
- (void)textGestureRecognized:(UIGestureRecognizer*)recognizer {
  if (recognizer.state != UIGestureRecognizerStateBegan && recognizer.state != UIGestureRecognizerStateChanged) return;
  NSMutableSet<UITouch*>* changed = [NSMutableSet set];
  for (UITouch* touch in _activeTouches) {
    if (![[_textTouches objectForKey:touch] containsObject:recognizer]) continue;
    PeachNativeDrag* contact = [_nativeDrags objectForKey:touch];
    if (contact && std::ranges::any_of(contact->scrolls, [&](const auto& start) {
      return recognizer == start.view.panGestureRecognizer && !start.consumes([contact translationForTouch:touch]);
    })) continue;
    // a focused field's caret gesture begins with the touch, which is still a tap until it moves or holds
    if (contact && contact->onField) {
      const CGPoint moved = [contact translationForTouch:touch];
      const NSTimeInterval left = contact->began + kFieldHold - NSProcessInfo.processInfo.systemUptime;
      if (left > 0 && hypot(moved.x, moved.y) < kFieldSlop) {
        if (recognizer.state == UIGestureRecognizerStateBegan)
          dispatch_after(dispatch_time(DISPATCH_TIME_NOW, left * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            if ([self->_nativeDrags objectForKey:touch] == contact && [self->_activeTouches containsObject:touch])
              [self dispatchPointers:PEACH_POINTER_CANCEL changed:[NSSet setWithObject:touch]
                time:NSProcessInfo.processInfo.systemUptime];
          });
        continue;
      }
    }
    [changed addObject:touch];
  }
  [self dispatchPointers:PEACH_POINTER_CANCEL changed:changed time:NSProcessInfo.processInfo.systemUptime];
}
- (void)trackTextGestures:(UITouch*)touch {
  UIView* input = textInputForTouch(touch);
  NSMutableArray<UIGestureRecognizer*>* gestures = nil;
  for (UIGestureRecognizer* recognizer in touch.gestureRecognizers) {
    if ([recognizer isKindOfClass:PeachGesturePeer.class]) continue;
    const BOOL selects = [recognizer isKindOfClass:PeachTextSelectionPress.class] &&
      static_cast<PeachTextSelectionPress*>(recognizer).selectsRange;
    if (!selects && !(isTextGesture(recognizer, input) && recognizer.cancelsTouchesInView)) continue;
    if (!gestures) gestures = [NSMutableArray array];
    [gestures addObject:recognizer];
    if ([_textGestures containsObject:recognizer]) continue;
    [recognizer addTarget:self action:@selector(textGestureRecognized:)];
    [_textGestures addObject:recognizer];
  }
  if (gestures) [_textTouches setObject:gestures forKey:touch];
}
- (void)input:(UIEvent*)event inWindow:(UIWindow*)window {
  if (event.type != UIEventTypeTouches) return;
  if ([window isKindOfClass:PeachInputWindow.class]) {
    if (_eventSequence == eventSequence) return;
    _eventSequence = eventSequence;
  } else {
    if (_externalEvent == event && _externalEventTime == event.timestamp) return;
    _externalEvent = event;
    _externalEventTime = event.timestamp;
  }
  // uikit overlays (context menus, sheets, app switcher) can steal a touch without sending
  // touchesCancelled back to this window; sweep any missing touches before processing new input.
  NSSet<UITouch*>* allTouches = event.allTouches;
  NSMutableSet<UITouch*>* stale = nil;
  for (UITouch* touch in _activeTouches) {
    UIView<PeachInputRoot>* root = [_roots objectForKey:touch];
    const BOOL sameWindow = !root || !root.window || root.window == window;
    if ((sameWindow || !touch.view || !touch.window) && ![allTouches containsObject:touch]) {
      if (!stale) stale = [NSMutableSet set];
      [stale addObject:touch];
    }
  }
  if (stale.count) [self dispatchPointers:PEACH_POINTER_CANCEL changed:stale time:event.timestamp];
  [self cancelViewTouchesMatching:^BOOL(UITouch* touch, UIView<PeachInputRoot>* root) {
    const BOOL sameWindow = !root || !root.window || root.window == window;
    return (sameWindow || !touch.view || !touch.window) && ![allTouches containsObject:touch];
  } time:event.timestamp];
  uint8_t phaseMask = 0;
  for (UITouch* touch in allTouches) {
    switch (touch.phase) {
      case UITouchPhaseBegan: phaseMask |= 1u; break;
      case UITouchPhaseMoved: phaseMask |= 2u; break;
      case UITouchPhaseEnded: phaseMask |= 4u; break;
      case UITouchPhaseCancelled: phaseMask |= 8u; break;
      default: break;
    }
  }
  static constexpr peach_pointer_phase phases[4] = {
    PEACH_POINTER_DOWN, PEACH_POINTER_MOVE, PEACH_POINTER_UP, PEACH_POINTER_CANCEL
  };
  static constexpr UITouchPhase nativePhases[4] = {
    UITouchPhaseBegan, UITouchPhaseMoved, UITouchPhaseEnded, UITouchPhaseCancelled
  };
  for (int phaseIndex = 0; phaseIndex < 4; ++phaseIndex) {
    if (!(phaseMask & (1u << phaseIndex))) continue;
    const peach_pointer_phase phase = phases[phaseIndex];
    const UITouchPhase native = nativePhases[phaseIndex];
    NSMutableSet<UITouch*>* changed = nil;
    for (UITouch* touch in allTouches) {
      if (touch.phase != native) continue;
      if (phase == PEACH_POINTER_DOWN && ![_activeTouches containsObject:touch]) {
        UIView<PeachInputRoot>* root = PeachInputRootOf(touch.view);
        if (!root || root.runtime != self.runtime) continue;
        [_roots setObject:root forKey:touch];
        [_parents setObject:touch.view.superview forKey:touch];
        [_activeTouches addObject:touch];
        [self nativeDragForTouch:touch];
        [self trackTextGestures:touch];
        NSUInteger slot = _touches.count;
        for (NSUInteger index = 0; index < _touches.count; ++index) {
          const void* stored = [_touches pointerAtIndex:index];
          if (stored == (__bridge void*)touch) { slot = index; break; }
          if (!stored && slot == _touches.count) slot = index;
        }
        if (slot == _touches.count) [_touches addPointer:(__bridge void*)touch];
        else [_touches replacePointerAtIndex:slot withPointer:(__bridge void*)touch];
      }
      if ([_activeTouches containsObject:touch]) {
        if (!changed) changed = [NSMutableSet set];
        [changed addObject:touch];
      }
    }
    if (changed.count) [self dispatchPointers:phase changed:changed time:event.timestamp];
  }
}
- (void)viewTouches:(NSSet<UITouch*>*)touches phase:(peach_touch_phase)phase root:(UIView<PeachInputRoot>*)view time:(NSTimeInterval)time {
  if (!_touches.count || !touches.count) return;
  std::vector<peach_pointer_point> points;
  for (NSUInteger index = 0; index < _touches.count; ++index) {
    UITouch* touch = (__bridge UITouch*)[_touches pointerAtIndex:index];
    if (!touch || ![touches containsObject:touch] || [_roots objectForKey:touch] != view) continue;
    const CGPoint point = [touch locationInView:view.inputCoordinateView], origin = coreTouchOrigin(view, self.runtime.core);
    points.push_back({uint32_t(index + 1), 0, point.x + origin.x, point.y + origin.y});
    if ((phase == PEACH_TOUCH_ENDED || phase == PEACH_TOUCH_CANCELLED) && ![_activeTouches containsObject:touch]) {
      [_roots removeObjectForKey:touch];
      [_touches replacePointerAtIndex:index withPointer:nullptr];
    }
  }
  if (!points.empty()) [self.runtime viewTouches:phase points:points.data() count:points.size() time:time * 1000];
}
- (void)highlightControl:(UIControl*)control highlighted:(BOOL)highlighted {
  for (NSUInteger index = 0; index < _touches.count; ++index) {
    UITouch* touch = (__bridge UITouch*)[_touches pointerAtIndex:index];
    if (![touch.view isDescendantOfView:control]) continue;
    peach_mount_input_highlight(self.runtime.core, self.runtime.surface, uint32_t(index + 1), highlighted);
    return;
  }
}
- (void)dispatchPointers:(peach_pointer_phase)phase changed:(NSSet<UITouch*>*)changed
    time:(NSTimeInterval)time {
  if (!changed.count) return;
  const bool terminal = phase == PEACH_POINTER_UP || phase == PEACH_POINTER_CANCEL;
  std::vector<peach_pointer_point> points;
  std::vector<peach_node> hits;
  std::vector<uint8_t> contentTouchDelays;
  std::vector<peach_pointer_point> fieldPoints;
  bool hasChanged = false;
  for (NSUInteger index = 0; index < _touches.count; ++index) {
    UITouch* touch = (__bridge UITouch*)[_touches pointerAtIndex:index];
    if (!touch || ![_activeTouches containsObject:touch]) continue;
    UIView<PeachInputRoot>* root = [_roots objectForKey:touch];
    const bool stationary = ![changed containsObject:touch];
    const bool moved = touch.view.superview != [_parents objectForKey:touch];
    PeachNativeDrag* contact = [_nativeDrags objectForKey:touch];
    const bool onField = contact && contact->onField;
    if (terminal && !stationary) {
      [_activeTouches removeObject:touch];
      [_textTouches removeObjectForKey:touch];
      [_nativeDrags removeObjectForKey:touch];
      // uikit can still deliver the view's release after its recognizers saw the lift,
      // unless the view moved.
      if (phase == PEACH_POINTER_CANCEL || moved) {
        [_roots removeObjectForKey:touch];
        [_touches replacePointerAtIndex:index withPointer:nullptr];
      }
    }
    if (!root) continue;
    const CGPoint point = [touch locationInView:root.inputCoordinateView], origin = coreTouchOrigin(root, self.runtime.core);
    const uint32_t pointer = uint32_t(index + 1);
    const double x = point.x + origin.x, y = point.y + origin.y;
    if (phase == PEACH_POINTER_DOWN) {
      peach_node hit = 0;
      if (!stationary) {
        UIView* target = PeachDrawnRowTouchTarget(touch.view);
        peach_node hitRoot = 0;
        bool nativeBar = false;
        for (UIView* view = target; view; view = view.superview) {
          if (PeachIsHitView(view)) {
            hitRoot = [(id<PeachHitView>)view peachNode];
            if (hitRoot) break;
          }
          if ([view isKindOfClass:UINavigationBar.class] || [view isKindOfClass:UITabBar.class]) {
            nativeBar = true;
            break;
          }
        }
        // native bar chrome owns this contact; a page hit would blur its focused field or
        // click the content under the bar, which can be a paused screen.
        if (!nativeBar)
          hit = peach_mount_hit_test_in_root(self.runtime.core, self.runtime.surface, hitRoot, x, y);
        UIView* host = [self.runtime.mount hitViewForNode:hit];
        // a ::before or ::after is hit for its element, and its view can stand beside that element's.
        const bool related = host && ([target isDescendantOfView:host] || [host isDescendantOfView:target] ||
            peach_core_impl::originSlot(self.runtime.core, peach_core_impl::slotOf(self.runtime.core, hitRoot)) ==
            peach_core_impl::slotOf(self.runtime.core, hit));
        if (!related) {
          if (!nativeBar) {
            NSString* core = hit ? (host ? PeachTapViewName(host) : @"a node with no view") : @"nothing";
            std::fprintf(stderr, "[peach] tap at %.0f,%.0f dropped: uikit hit %s, but the core hit %s, off that view's path\n",
                         x, y, PeachTapViewName(target).UTF8String, core.UTF8String);
          }
          [_touches replacePointerAtIndex:index withPointer:nullptr];
          [_roots removeObjectForKey:touch];
          [_activeTouches removeObject:touch];
          [_textTouches removeObjectForKey:touch];
          [_nativeDrags removeObjectForKey:touch];
          continue;
        }
      }
      hits.push_back(hit);
      contentTouchDelays.push_back(
          stationary ? 0u : delaysContentTouches(PeachDrawnRowTouchTarget(touch.view), onField));
    }
    points.push_back({pointer, stationary ? 1u : 0u, x, y});
    // no responder callback reaches a view uikit dropped or the mount moved, so its lift ends
    // the view's touches and a drop cancels them; cancelling a pointer clears its touch slot
    // before touchesCancelled reaches the view.
    const bool lifted = phase == PEACH_POINTER_UP && touch.view && moved;
    if (!stationary && (phase == PEACH_POINTER_CANCEL || (!onField && (lifted || !touch.view)))) {
      uint32_t beganContentGesture = 0;
      peach_mount_input_view_touches(self.runtime.core, self.runtime.surface,
        lifted ? PEACH_TOUCH_ENDED : PEACH_TOUCH_CANCELLED, &points.back(), 1, time * 1000, &beganContentGesture);
    } else if (!stationary && onField) fieldPoints.push_back(points.back());
    hasChanged |= !stationary;
  }
  if (hasChanged)
    [self.runtime pointers:phase points:points.data() count:points.size() time:time * 1000
      hits:hits.empty() ? nullptr : hits.data()
      delaysContentTouches:contentTouchDelays.empty() ? nullptr : contentTouchDelays.data()];
  // a field's own gestures take its touch before the view hears of it
  if (!fieldPoints.empty())
    [self.runtime viewTouches:phase == PEACH_POINTER_DOWN ? PEACH_TOUCH_BEGAN : phase == PEACH_POINTER_UP ? PEACH_TOUCH_ENDED : PEACH_TOUCH_MOVED
        points:fieldPoints.data() count:fieldPoints.size() time:time * 1000];
  if (terminal) [self finishScrollHoldsForTouches:changed];
}
- (void)finishScrollHoldsForTouches:(NSSet<UITouch*>*)ended {
  if (!_scrollHolds.count && !_scrollHandles.count) return;
  NSMutableArray<NSNumber*>* finishKeys = nil;
  for (NSNumber* key in _scrollHolds) {
    PeachScrollHold* hold = _scrollHolds[key];
    UITouch* touch = hold.touch;
    if (!touch || [ended containsObject:touch] ||
        touch.phase == UITouchPhaseEnded || touch.phase == UITouchPhaseCancelled) {
      if (!finishKeys) finishKeys = [NSMutableArray array];
      [finishKeys addObject:key];
    }
  }
  for (NSNumber* key in finishKeys) {
    PeachScrollHold* hold = _scrollHolds[key];
    [_scrollHolds removeObjectForKey:key];
    [hold finishOnTouchEnd];
  }
  NSMutableArray<NSNumber*>* staleHandles = nil;
  for (NSNumber* key in _scrollHandles.keyEnumerator) {
    UITouch* touch = [_scrollTouches objectForKey:key];
    if (!touch || [ended containsObject:touch] ||
        touch.phase == UITouchPhaseEnded || touch.phase == UITouchPhaseCancelled) {
      if (!staleHandles) staleHandles = [NSMutableArray array];
      [staleHandles addObject:key];
    }
  }
  for (NSNumber* key in staleHandles) {
    [_scrollHandles removeObjectForKey:key];
    [_scrollTouches removeObjectForKey:key];
  }
}
- (BOOL)view:(UIView*)view belongsToPeer:(PeachGesturePeer*)peer {
  if (!view || !peer) return NO;
  if (peer.view && (view == peer.view || [view isDescendantOfView:peer.view])) return YES;
  peach_core* core = self.runtime.core;
  if (!core || !peer.node) return NO;
  const peach_core_impl::SurfaceScope scope(core, self.runtime.surface);
  if (!scope) return NO;
  const int targetSlot = peach_core_impl::surfaceSlot(core, peer.node);
  if (targetSlot < 0) return NO;
  // css position projection can hoist z-indexed descendants out of a non-stacking-context gesture host.
  for (UIView* current = view; current; current = current.superview) {
    if (!PeachIsHitView(current)) continue;
    const peach_node node = [(id<PeachHitView>)current peachNode];
    if (!node) continue;
    int slot = peach_core_impl::surfaceSlot(core, node);
    while (slot >= 0) {
      if (slot == targetSlot) return YES;
      slot = core->table->integers(slot)[peach_scene::kParent];
    }
    return NO;
  }
  return NO;
}
- (uint32_t)findScrollForRecognizer:(peach_recognizer)handle axis:(int)axis {
  const auto found = _peers.find(handle);
  PeachGesturePeer* peer = found == _peers.end() ? nil : found->second;
  if (!peer || !peer.view) return 0;
  UITouch* touch = peer.activeTouch;
  if (!touch) {
    for (UITouch* candidate in _activeTouches) {
      if ([self view:candidate.view belongsToPeer:peer]) { touch = candidate; break; }
    }
  }
  if (!touch) return 0;
  PeachNativeDrag* drag = [self nativeDragForTouch:touch];
  if (!drag) return 0;
  for (const auto& start : drag->scrolls) {
    UIScrollView* scroll = start.view;
    if (!scroll || !scroll.scrollEnabled || scroll.hidden || scroll.alpha <= 0.01) continue;
    if (![self view:scroll belongsToPeer:peer]) continue;
    const UIEdgeInsets inset = scroll.adjustedContentInset;
    const CGSize content = scroll.contentSize, bounds = scroll.bounds.size;
    const CGFloat maxX = MAX(0.0, content.width + inset.left + inset.right - bounds.width);
    const CGFloat maxY = MAX(0.0, content.height + inset.top + inset.bottom - bounds.height);
    const BOOL matches = axis == 0
      ? (maxX > 1.0)
      : (maxY > 1.0 || scroll.alwaysBounceVertical ||
         ([scroll isKindOfClass:PeachScrollView.class] && static_cast<PeachScrollView*>(scroll).cssScroll && scroll.bouncesVertically));
    if (!matches) continue;
    for (NSNumber* key in _scrollHandles.keyEnumerator) {
      if ([_scrollHandles objectForKey:key] == scroll && [_scrollTouches objectForKey:key] == touch)
        return key.unsignedIntValue;
    }
    const uint32_t scrollId = ++_nextScrollId;
    [_scrollHandles setObject:scroll forKey:@(scrollId)];
    [_scrollTouches setObject:touch forKey:@(scrollId)];
    return scrollId;
  }
  return 0;
}
- (void)noteInputTracking:(PeachGestureInput*)input {
  if (input) [_trackingInputs addObject:input];
}
- (void)noteInputEnded:(PeachGestureInput*)input {
  if (input) [_trackingInputs removeObject:input];
}
- (void)cancelViewTouchesMatching:(BOOL (^)(UITouch* touch, UIView<PeachInputRoot>* root))match time:(NSTimeInterval)time {
  if (!_touches.count) return;
  std::vector<peach_pointer_point> points;
  for (NSUInteger index = 0; index < _touches.count; ++index) {
    UITouch* touch = (__bridge UITouch*)[_touches pointerAtIndex:index];
    if (!touch || [_activeTouches containsObject:touch]) continue;
    UIView<PeachInputRoot>* root = [_roots objectForKey:touch];
    if (!match(touch, root)) continue;
    if (root && self.runtime.core) {
      const CGPoint point = [touch locationInView:root.inputCoordinateView], origin = coreTouchOrigin(root, self.runtime.core);
      points.push_back({uint32_t(index + 1), 0, point.x + origin.x, point.y + origin.y});
    }
    [_roots removeObjectForKey:touch];
    [_touches replacePointerAtIndex:index withPointer:nullptr];
  }
  if (!points.empty()) [self.runtime viewTouches:PEACH_TOUCH_CANCELLED points:points.data() count:points.size() time:time * 1000];
}
- (void)cancelPeer:(PeachGesturePeer*)peer {
  if (peer.state == UIGestureRecognizerStateBegan || peer.state == UIGestureRecognizerStateChanged) {
    peer.applying = YES;
    peer.state = UIGestureRecognizerStateCancelled;
    peer.applying = NO;
  } else if (peer.state == UIGestureRecognizerStatePossible && peer.numberOfTouches > 0) {
    peer.applying = YES;
    peer.state = UIGestureRecognizerStateFailed;
    peer.applying = NO;
  }
}
- (BOOL)ownsPan:(uint8_t)direction inView:(UIView*)view competingWith:(UIGestureRecognizer*)recognizer {
  PeachJSC* runtime = self.runtime;
  peach_core* core = runtime.core;
  if (!core) return NO;
  const auto surface = core->surfaces.find(runtime.surface);
  if (surface == core->surfaces.end() || !surface->second->input) return NO;
  for (NSUInteger slot = 0; slot < _touches.count; ++slot) {
    UITouch* touch = (__bridge UITouch*)[_touches pointerAtIndex:slot];
    if (touch && [_activeTouches containsObject:touch] &&
        [[_roots objectForKey:touch] isDescendantOfView:view] &&
        [touch.gestureRecognizers containsObject:recognizer] &&
        surface->second->input->owns_pan(uint32_t(slot + 1), direction)) return YES;
  }
  return NO;
}
- (void)cancelTouchesInView:(UIView*)view {
  NSTimeInterval time = 0;
  if (_activeTouches.count) {
    NSMutableSet<UITouch*>* changed = [NSMutableSet set];
    for (UITouch* touch in _activeTouches) {
      if (![[_roots objectForKey:touch] isDescendantOfView:view]) continue;
      [changed addObject:touch];
      time = MAX(time, touch.timestamp);
    }
    if (changed.count) [self dispatchPointers:PEACH_POINTER_CANCEL changed:changed time:time];
  }
  if (_touches.count) {
    const NSTimeInterval cancelTime = time > 0 ? time : NSProcessInfo.processInfo.systemUptime;
    [self cancelViewTouchesMatching:^BOOL(UITouch*, UIView<PeachInputRoot>* root) {
      return !root || [root isDescendantOfView:view];
    } time:cancelTime];
  }
  std::vector<PeachGesturePeer*> peers;
  for (const auto& [_, peer] : _peers) {
    const UIGestureRecognizerState state = peer.state;
    if (state == UIGestureRecognizerStateBegan || state == UIGestureRecognizerStateChanged ||
        (state == UIGestureRecognizerStatePossible && peer.numberOfTouches > 0))
      peers.push_back(peer);
  }
  for (PeachGesturePeer* peer : peers) {
    if (![peer.view isDescendantOfView:view]) continue;
    [self cancelPeer:peer];
  }
  if (_trackingInputs.count) {
    NSArray<PeachGestureInput*>* inputs = _trackingInputs.allObjects;
    for (PeachGestureInput* input in inputs) {
      UIView* root = input.view;
      if (!root) { [_trackingInputs removeObject:input]; continue; }
      if ([root isDescendantOfView:view] || ([view isDescendantOfView:root] && !_activeTouches.count))
        [input cancelTracking];
    }
  }
}
- (void)sceneWillDeactivate:(NSNotification*)notification {
  UIScene* scene = [notification.object isKindOfClass:UIScene.class] ? static_cast<UIScene*>(notification.object) : nil;
  [self cancelTouchesInScene:scene];
}
- (void)cancelAllTouches {
  [self cancelTouchesInScene:nil];
}
- (void)cancelTouchesInScene:(UIScene*)scene {
  const NSTimeInterval now = NSProcessInfo.processInfo.systemUptime;
  if (_activeTouches.count) {
    NSMutableSet<UITouch*>* changed = scene ? [NSMutableSet set] : [_activeTouches mutableCopy];
    if (scene) {
      for (UITouch* touch in _activeTouches) {
        UIView<PeachInputRoot>* root = [_roots objectForKey:touch];
        UIWindowScene* touchScene = root.window.windowScene ?: touch.window.windowScene;
        if (touchScene == scene) [changed addObject:touch];
      }
    }
    if (changed.count) [self dispatchPointers:PEACH_POINTER_CANCEL changed:changed time:now];
  }
  [self cancelViewTouchesMatching:^BOOL(UITouch* touch, UIView<PeachInputRoot>* root) {
    if (!scene) return YES;
    UIWindowScene* touchScene = root.window.windowScene ?: touch.window.windowScene;
    return touchScene == scene;
  } time:now];
  std::vector<PeachGesturePeer*> peers;
  for (const auto& [_, peer] : _peers) {
    const UIGestureRecognizerState state = peer.state;
    if (state == UIGestureRecognizerStateBegan || state == UIGestureRecognizerStateChanged ||
        (state == UIGestureRecognizerStatePossible && peer.numberOfTouches > 0))
      peers.push_back(peer);
  }
  for (PeachGesturePeer* peer : peers) {
    if (scene && peer.view.window.windowScene != scene) continue;
    [self cancelPeer:peer];
  }
  if (_trackingInputs.count) {
    NSArray<PeachGestureInput*>* inputs = _trackingInputs.allObjects;
    for (PeachGestureInput* input in inputs) {
      UIView* root = input.view;
      if (!root) { [_trackingInputs removeObject:input]; continue; }
      if (scene && root.window.windowScene != scene) continue;
      [input cancelTracking];
    }
  }
}
- (void)close {
  [NSNotificationCenter.defaultCenter removeObserver:self];
  peach_core_set_gesture_host(self.runtime.core, nullptr);
  [_roots removeAllObjects]; [_activeTouches removeAllObjects]; _touches.count = 0;
  for (UIGestureRecognizer* recognizer in _textGestures)
    [recognizer removeTarget:self action:@selector(textGestureRecognized:)];
  [_textTouches removeAllObjects]; [_textGestures removeAllObjects];
  [_nativeDrags removeAllObjects];
  for (const auto& [_, peer] : _peers) { peer.owner = nil; [peer.view removeGestureRecognizer:peer]; }
  for (PeachGestureInput* input in _inputs.objectEnumerator) [input.view removeGestureRecognizer:input];
  for (UIPanGestureRecognizer* scroll in _indirectScrolls.objectEnumerator) [scroll.view removeGestureRecognizer:scroll];
  for (UIPinchGestureRecognizer* pinch in _indirectPinches.objectEnumerator) [pinch.view removeGestureRecognizer:pinch];
  for (NSNumber* node in _switches) {
    [_switches[node] removeFromSuperview];
    [self gestureNode:node.unsignedLongLongValue];
  }
  _peers.clear(); [_switches removeAllObjects]; [_inputs removeAllObjects]; [_trackingInputs removeAllObjects];
  [_indirectScrolls removeAllObjects]; [_indirectPinches removeAllObjects];
  for (PeachScrollHold* hold in _scrollHolds.allValues) [hold releaseHold];
  [_scrollHolds removeAllObjects];
  [_scrollHandles removeAllObjects];
  [_scrollTouches removeAllObjects];
  _recognizerCore = nullptr;
  _records.clear();
  _unsyncedRecords.clear();
  for (const auto& [node, _] : _nodeRecords) [self gestureNode:node];
  _nodeRecords.clear();
}
@end

void PeachPrepareGestures(PeachJSC* runtime, JSGlobalContextRef context) {
  PeachGestures* gestures = objc_getAssociatedObject(runtime, &association);
  if (!gestures) {
    gestures = [PeachGestures new]; gestures.runtime = runtime;
    objc_setAssociatedObject(runtime, &association, gestures, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  gestures.context = context; runtime.mount.gestures = gestures;
  const peach_gesture_host host{(__bridge void*)gestures,
    [](void* user, peach_recognizer handle, const peach_gesture_event* event, double time, uint32_t compatibility) {
      return int([(__bridge PeachGestures*)user event:handle value:event time:time compatibility:compatibility != 0]);
    },
    [](void* user, peach_recognizer handle, peach_pointer_phase phase, const peach_gesture_pointer* points,
       size_t count, double time, uint32_t contentTouch) {
      PeachGestures* owner = (__bridge PeachGestures*)user;
      JSGlobalContextRef ctx = owner.context;
      if (!ctx) return;
      peach::JscApiLock lock(ctx);
      const auto& k = gestureKeys();
      JSObjectRef list = JSObjectMakeArray(ctx, 0, nullptr, nullptr);
      JSValueProtect(ctx, list);
      for (size_t index = 0; index < count; ++index) {
        JSObjectRef item = JSObjectMake(ctx, nullptr, nullptr);
        JSValueProtect(ctx, item);
        setNum(ctx, item, k.pointer, points[index].pointer);
        setBool(ctx, item, k.stationary, points[index].stationary != 0);
        setNum(ctx, item, k.x, points[index].x);
        setNum(ctx, item, k.y, points[index].y);
        setNum(ctx, item, k.surfaceX, points[index].surface_x);
        setNum(ctx, item, k.surfaceY, points[index].surface_y);
        JSObjectSetPropertyAtIndex(ctx, list, static_cast<unsigned>(index), item, nullptr);
        JSValueUnprotect(ctx, item);
      }
      const JSValueRef args[4] = {
        handleString(ctx, handle),
        JSValueMakeNumber(ctx, phase),
        list,
        JSValueMakeBoolean(ctx, contentTouch != 0),
      };
      [owner.runtime invoke:"peachGesturePointer" count:4 args:args];
      JSValueUnprotect(ctx, list);
    },
    [](void* user, peach_recognizer handle, const int* pointers, size_t count) {
      PeachGestures* owner = (__bridge PeachGestures*)user;
      const auto found = owner->_peers.find(handle);
      PeachGesturePeer* peer = found == owner->_peers.end() ? nil : found->second;
      if (!peer) return 1;
      for (size_t i = 0; i < count; ++i) {
        const int pointer = pointers[i];
        if (pointer <= 0 || size_t(pointer) > owner->_touches.count) continue;
        UITouch* touch = (__bridge UITouch*)[owner->_touches pointerAtIndex:size_t(pointer - 1)];
        if (touch && ![peer allowsActivationForTouch:touch]) return 0;
      }
      return 1;
    }};
  peach_core_set_gesture_host(runtime.core, &host);
}
void PeachCloseGestures(PeachJSC* runtime) { [objc_getAssociatedObject(runtime, &association) close]; }

void PeachDeliverViewTouches(UIView<PeachInputRoot>* root, peach_touch_phase phase, NSSet<UITouch*>* touches, UIEvent* event) {
  [objc_getAssociatedObject(root.runtime, &association) viewTouches:touches phase:phase root:root time:event.timestamp];
}

void PeachHighlightControl(UIControl* control, BOOL highlighted) {
  PeachJSC* runtime = PeachInputRootOf(control.superview).runtime;
  if (runtime) [objc_getAssociatedObject(runtime, &association) highlightControl:control highlighted:highlighted];
}

BOOL PeachContentOwnsPan(PeachInputView* view, UIGestureRecognizer* recognizer, uint8_t direction) {
  PeachJSC* runtime = view.runtime;
  return runtime && [objc_getAssociatedObject(runtime, &association) ownsPan:direction inView:view competingWith:recognizer];
}

peach_node PeachRangeTextAtPoint(UIView* hitView, UIView* coordinateView, CGPoint point) {
  UIView<PeachInputRoot>* root = PeachInputRootOf(hitView);
  PeachJSC* runtime = root.runtime;
  peach_core* core = runtime.core;
  if (!core) return 0;
  point = [root.inputCoordinateView convertPoint:point fromView:coordinateView];
  const CGPoint origin = coreTouchOrigin(root, core);
  peach_node hitRoot = 0;
  for (UIView* view = PeachDrawnRowTouchTarget(hitView); view && !hitRoot; view = view.superview)
    if (PeachIsHitView(view)) hitRoot = [(id<PeachHitView>)view peachNode];
  const peach_node hit = peach_mount_hit_test_in_root(core, runtime.surface, hitRoot,
      point.x + origin.x, point.y + origin.y);
  return hit && peach_text_selectable(core, hit) == 2 ? hit : 0;
}

void PeachCancelTouchesInView(UIView<PeachInputRoot>* view) {
  PeachJSC* runtime = view.runtime;
  if (runtime) [objc_getAssociatedObject(runtime, &association) cancelTouchesInView:view];
}

void PeachCancelTouchesContainingView(UIView* view) {
  PeachCancelTouchesInView(PeachInputRootOf(view));
}

void PeachCancelAllTouchesContainingView(UIView* view) {
  for (auto* root = PeachInputRootOf(view); root; root = PeachInputRootOf(root.superview)) {
    if (PeachJSC* runtime = root.runtime) {
      [objc_getAssociatedObject(runtime, &association) cancelAllTouches];
      return;
    }
  }
  // toolbar slots and reparented native triggers can sit outside any PeachInputView;
  // sweep all active gesture hosts so dismissals never leave list rows stuck active.
  for (PeachGestures* gestures in activeGestures.allObjects) {
    [gestures cancelAllTouches];
  }
}

BOOL PeachGestureCall(PeachJSC* runtime, JSContextRef context, size_t count,
    const JSValueRef* args, JSValueRef* exception, JSValueRef* result) {
  if (!count) return NO;
  JSStringRef operation = JSValueToStringCopy(context, args[0], exception);
  const size_t length = JSStringGetMaximumUTF8CStringSize(operation);
  std::vector<char> bytes(length); JSStringGetUTF8CString(operation, bytes.data(), length); JSStringRelease(operation);
  const std::string op(bytes.data());
  if (!op.starts_with("gesture")) return NO;
  PeachGestures* owner = objc_getAssociatedObject(runtime, &association);
  if (op == "gestureSwitchSize") {
    const CGSize size = [[UISwitch new] sizeThatFits:CGSizeZero];
    const auto& k = gestureKeys();
    JSObjectRef obj = JSObjectMake(context, nullptr, nullptr);
    setNum(context, obj, k.width, size.width);
    setNum(context, obj, k.height, size.height);
    *result = obj;
  } else if (op == "gestureRemoveSwitch") {
    const uint64_t node = JSValueToUInt64(context, args[1], exception);
    [owner->_switches[@(node)] removeFromSuperview]; [owner->_switches removeObjectForKey:@(node)];
    [owner gestureNode:node];
  } else if (op == "gestureSwitch") {
    const uint64_t node = JSValueToUInt64(context, args[1], exception);
    JSStringRef source = JSValueToStringCopy(context, args[2], exception);
    const size_t size = JSStringGetMaximumUTF8CStringSize(source);
    std::vector<char> text(size); JSStringGetUTF8CString(source, text.data(), size); JSStringRelease(source);
    NSDictionary* config = [NSJSONSerialization JSONObjectWithData:[[NSString stringWithUTF8String:text.data()]
      dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
    PeachGestureSwitch* control = owner->_switches[@(node)];
    if (!control) {
      control = [PeachGestureSwitch new]; control.owner = owner; control.node = node; owner->_switches[@(node)] = control;
      [owner gestureNode:node];
    }
    control.on = [config[@"value"] boolValue]; control.enabled = ![config[@"disabled"] boolValue];
    control.accessibilityLabel = config[@"label"];
    control.accessibilityHint = config[@"hint"];
    control.accessibilityIdentifier = config[@"identifier"];
    const auto color = [](id value) -> UIColor* {
      if (![value isKindOfClass:NSNumber.class]) return nil;
      const uint32_t argb = [value unsignedIntValue];
      return [UIColor colorWithRed:((argb >> 16) & 255) / 255.0 green:((argb >> 8) & 255) / 255.0 blue:(argb & 255) / 255.0 alpha:(argb >> 24) / 255.0];
    };
    control.onTintColor = color(config[@"onTint"]); control.thumbTintColor = color(config[@"thumbTint"]);
    control.backgroundColor = color(config[@"offTint"]); control.layer.cornerRadius = control.bounds.size.height / 2;
    [owner synchronizeAfterLayout:YES];
  } else if (op == "gestureScrollFind") {
    if (count < 3) { *result = JSValueMakeNumber(context, 0); return YES; }
    const peach_recognizer handle = JSValueToUInt64(context, args[1], exception);
    const int axis = static_cast<int>(JSValueToNumber(context, args[2], exception));
    *result = JSValueMakeNumber(context, [owner findScrollForRecognizer:handle axis:axis]);
  } else if (op == "gestureScrollOffset") {
    if (count < 2) { *result = JSValueMakeNull(context); return YES; }
    const uint32_t scrollId = static_cast<uint32_t>(JSValueToNumber(context, args[1], exception));
    UIScrollView* scroll = [owner->_scrollHandles objectForKey:@(scrollId)];
    if (!scroll) {
      *result = JSValueMakeNull(context);
    } else {
      const UIEdgeInsets inset = scroll.adjustedContentInset;
      const CGPoint offset = scroll.contentOffset;
      const JSValueRef values[2] = {
        JSValueMakeNumber(context, offset.x + inset.left),
        JSValueMakeNumber(context, offset.y + inset.top),
      };
      *result = JSObjectMakeArray(context, 2, values, exception);
    }
  } else if (op == "gestureScrollHold") {
    if (count < 6) { *result = JSValueMakeUndefined(context); return YES; }
    const uint32_t scrollId = static_cast<uint32_t>(JSValueToNumber(context, args[1], exception));
    const BOOL holdX = JSValueToNumber(context, args[2], exception) != 0;
    const double x = JSValueToNumber(context, args[3], exception);
    const BOOL holdY = JSValueToNumber(context, args[4], exception) != 0;
    const double y = JSValueToNumber(context, args[5], exception);
    UIScrollView* scroll = [owner->_scrollHandles objectForKey:@(scrollId)];
    if (scroll && (holdX || holdY)) {
      PeachScrollHold* hold = owner->_scrollHolds[@(scrollId)];
      if (!hold) {
        hold = [[PeachScrollHold alloc] initWithScroll:scroll];
        owner->_scrollHolds[@(scrollId)] = hold;
      }
      hold.touch = [owner->_scrollTouches objectForKey:@(scrollId)];
      [hold applyHoldX:holdX x:x holdY:holdY y:y];
    }
    *result = JSValueMakeUndefined(context);
  } else if (op == "gestureScrollRelease") {
    if (count < 2) { *result = JSValueMakeUndefined(context); return YES; }
    const uint32_t scrollId = static_cast<uint32_t>(JSValueToNumber(context, args[1], exception));
    PeachScrollHold* hold = owner->_scrollHolds[@(scrollId)];
    if (hold) {
      [owner->_scrollHolds removeObjectForKey:@(scrollId)];
      [hold releaseHold];
    }
    *result = JSValueMakeUndefined(context);
  } else return NO;
  return YES;
}
